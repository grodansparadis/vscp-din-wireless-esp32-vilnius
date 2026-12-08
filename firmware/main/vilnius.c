/*
  vilnius.c - VSCP Vilnius A/D module for the ESP32: the node

  The VSCP firmware (vscp-firmware, vscp-firmware-level2.c) runs in one task,
  the VSCP core task. It runs as a Level I node when the transport is CAN
  (nickname discovery, CAN4VSCP frames) and as a Level II node when the
  transport is Wi-Fi. It handles the VSCP protocol (register read/write, page
  select, ...) and this file does the Vilnius work:

   - four A/D channels, read every 10 ms and scaled to 10-bit values
     (0-1023 for 0-5 V) as on the CAN4VSCP Vilnius
   - periodic A/D value events (CLASS1.DATA) and measurement events
     (k * voltage + m as a float, class and type set in page 1)
   - low and high alarms with hysteresis (CLASS1.ALARM, alarm status)
   - the lowest and highest value read on each channel
   - two I/O channels, inputs or outputs, with On/Off or TurnOn/TurnOff
     events when an input changes
   - CLASS1.CONTROL, Sync status reports
   - the decision matrix: four Level I rows on page 2, actions SET, CLR,
     TOGGLE (I/O outputs), STATUS and STATUSALL

  The decision matrix is run here and not by the vscp-firmware code, so the
  actions work the same on both transports.

  Events from the transports come in through a queue (vscp_core_post) and
  events from the node are given to the active transport(s).

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2015-2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <stdint.h>
#include <string.h>
#include <sys/time.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <driver/gpio.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <nvs.h>
#include <sdkconfig.h>

#include "vscp-compiler.h"
#include "vscp-projdefs.h"

#include <vscp-class.h>
#include <vscp-crc.h>
#include <vscp-firmware-helper.h>
#include <vscp-firmware-level2.h>
#include <vscp-type.h>
#include <vscp.h>

#include "vilnius.h"

static const char *TAG = "vilnius";

#define CORE_QUEUE_SIZE    32
#define CORE_TASK_STACK    8192
#define CORE_TASK_PRIORITY 5
#define CORE_LOOP_MS       1 // Longest wait for an event: report intervals are in milliseconds

#define NVS_NAMESPACE "vilnius"
#define NVS_KEY_REGS  "regs"
#define REGS_VERSION  1

#define NICKNAME_FREE 0xffff // No nickname (Level I nickname discovery)

// Priorities as on the CAN4VSCP Vilnius (0 = highest)
#define PRIO_ALARM VSCP_PRIORITY_0
#define PRIO_EVENT VSCP_PRIORITY_3

#define IO_DEBOUNCE 2 // Samples (VILNIUS_SAMPLE_MS apart) an input must be stable

// Saved registers, as they are read and written. The A/D value registers
// (page 0, 19-26) and the I/O state (80) are not saved; their bytes here are
// not used.
typedef struct {
  uint8_t version; // REGS_VERSION
  uint8_t page0[REG0_COUNT];
  uint8_t page1[REG1_SAVED_COUNT];
  uint8_t dm[REG2_DM_COUNT]; // Page 2
  uint8_t user_id[5];
  uint16_t nickname;
} vilnius_regs_t;

static vilnius_regs_t s_regs;

// A/D readings, 10-bit (0-1023 for 0-5 V), before the A input doubling.
// Only used by the core task.
static uint16_t s_ad_raw[VILNIUS_AD_CHANNELS];
static uint8_t s_ad_ok[VILNIUS_AD_CHANNELS]; // The channel has a GPIO and was read

static uint8_t s_low_alarm[VILNIUS_AD_CHANNELS];  // In low alarm (until the value is back over low + hysteresis)
static uint8_t s_high_alarm[VILNIUS_AD_CHANNELS]; // In high alarm (until the value is back under high - hysteresis)

static uint32_t s_ad_report_at[VILNIUS_AD_CHANNELS];   // Last A/D value event
static uint32_t s_meas_report_at[VILNIUS_AD_CHANNELS]; // Last measurement event
static uint32_t s_sample_at;                           // Last A/D read and I/O poll

// I/O: output latch (bit n = I/O n), as the PIC port latch: kept also while
// the channel is an input, and driven when it becomes an output
static uint8_t s_io_latch;
static uint8_t s_io_in;                       // Debounced input levels
static uint8_t s_io_raw;                      // Last input levels read
static uint8_t s_io_count[VILNIUS_IO_CHANNELS]; // Samples the raw level has been stable

static const int s_io_gpio[VILNIUS_IO_CHANNELS] = { CONFIG_VILNIUS_IO0_GPIO, CONFIG_VILNIUS_IO1_GPIO };

static int s_transport;
static QueueHandle_t s_queue;
static vscp_frmw2_firmware_context_t s_fw;

static int s_save_pending;   // Registers changed and not saved yet
static uint32_t s_save_time; // Time of the last change
static int s_minmax_pending; // Lowest/highest values changed and not saved yet
static uint32_t s_minmax_time;
static volatile int s_restart_requested;
static volatile uint32_t s_ip_addr; // IPv4 address, network byte order (set by the Wi-Fi code)

// ****************************************************************************
//                                  Helpers
// ****************************************************************************

static uint32_t
millis(void)
{
  return (uint32_t) (esp_timer_get_time() / 1000);
}

uint64_t
vscp_core_timestamp_ns(void)
{
  struct timeval tv;
  gettimeofday(&tv, NULL);
  if (tv.tv_sec > 1600000000) { // The time is set (SNTP)
    return (uint64_t) tv.tv_sec * 1000000000ull + (uint64_t) tv.tv_usec * 1000ull;
  }
  return (uint64_t) esp_timer_get_time() * 1000ull;
}

const uint8_t *
vscp_core_guid(void)
{
  return s_fw.guid;
}

void
vscp_core_set_ip(uint32_t addr)
{
  s_ip_addr = addr; // Copied to the firmware context by the core task
}

void
vscp_core_request_restart(void)
{
  s_restart_requested = 1;
}

int
vscp_core_post(vscp_event_t *pev)
{
  if (NULL == pev) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  if ((NULL == s_queue) || (pdTRUE != xQueueSend(s_queue, &pev, 0))) {
    return VSCP_ERROR_FIFO_FULL; // The caller still owns the event
  }
  return VSCP_ERROR_SUCCESS;
}

// 16-bit register pair, MSB first
static uint16_t
get16(const uint8_t *p)
{
  return (uint16_t) ((p[0] << 8) | p[1]);
}

static void
put16(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t) (v >> 8);
  p[1] = (uint8_t) (v & 0xff);
}

// 32-bit float in four registers, MSB first
static float
get_float(const uint8_t *p)
{
  uint32_t u = ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3];
  float f;
  memcpy(&f, &u, sizeof(f));
  return f;
}

static void
put_float(uint8_t *p, float f)
{
  uint32_t u;
  memcpy(&u, &f, sizeof(u));
  p[0] = (uint8_t) (u >> 24);
  p[1] = (uint8_t) (u >> 16);
  p[2] = (uint8_t) (u >> 8);
  p[3] = (uint8_t) u;
}

static int
is_active(void)
{
  return (FRMW2_STATE_ACTIVE == s_fw.state);
}

// ****************************************************************************
//                              Saved registers
// ****************************************************************************

static void
regs_defaults(void)
{
  uint16_t nickname = s_regs.nickname;
  uint8_t transport = s_regs.page0[REG0_TRANSPORT];
  int keep          = (REGS_VERSION == s_regs.version); // Restore defaults keeps nickname and transport

  // As the CAN4VSCP Vilnius firmware sets its EEPROM
  memset(&s_regs, 0, sizeof(s_regs));
  s_regs.version = REGS_VERSION;

  for (int ch = 0; ch < VILNIUS_AD_CHANNELS; ch++) {
    s_regs.page0[REG0_CH0_ZONE + 2 * ch]    = (uint8_t) (ch + 1); // A/D channel 0-3: zone/subzone 1-4
    s_regs.page0[REG0_CH0_SUBZONE + 2 * ch] = (uint8_t) (ch + 1);
    s_regs.page0[REG0_HYSTERESIS_CH0 + ch]  = 200;
    put16(&s_regs.page0[REG0_ABS_LOW_CH0 + 2 * ch], 0xffff); // Lowest reading: none yet
    put16(&s_regs.page0[REG0_ABS_HIGH_CH0 + 2 * ch], 0);     // Highest reading: none yet

    // Measurement: CLASS1.MEASUREMENT, Electrical potential (V), k = 1, m = 0
    s_regs.page1[REG1_MEAS_SETTING_CH0 + 3 * ch] = 0;
    s_regs.page1[REG1_MEAS_CLASS_CH0 + 3 * ch]   = VSCP_CLASS1_MEASUREMENT;
    s_regs.page1[REG1_MEAS_TYPE_CH0 + 3 * ch]    = VSCP_TYPE_MEASUREMENT_ELECTRICAL_POTENTIAL;
    put_float(&s_regs.page1[REG1_K_CH0 + 4 * ch], 1.0f);
    put_float(&s_regs.page1[REG1_M_CH0 + 4 * ch], 0.0f);
  }
  for (int ch = 0; ch < VILNIUS_IO_CHANNELS; ch++) {
    s_regs.page0[REG0_IO0_ZONE + 2 * ch]    = (uint8_t) (ch + 5); // I/O channel 0-1: zone/subzone 5-6
    s_regs.page0[REG0_IO0_SUBZONE + 2 * ch] = (uint8_t) (ch + 5);
  }
  // Zone, subzone, control registers, report intervals, alarm set points:
  // zero. I/O control zero: both I/O channels are outputs.

  if (keep) {
    s_regs.nickname              = nickname;
    s_regs.page0[REG0_TRANSPORT] = transport;
  }
  else {
    s_regs.nickname = NICKNAME_FREE;
#ifdef CONFIG_VILNIUS_TRANSPORT_DEFAULT_WIFI
    s_regs.page0[REG0_TRANSPORT] = VILNIUS_TRANSPORT_WIFI;
#else
    s_regs.page0[REG0_TRANSPORT] = VILNIUS_TRANSPORT_CAN;
#endif
  }
}

static void
regs_load(void)
{
  nvs_handle_t h;
  size_t size = sizeof(s_regs);
  if ((ESP_OK == nvs_open(NVS_NAMESPACE, NVS_READONLY, &h))) {
    esp_err_t rv = nvs_get_blob(h, NVS_KEY_REGS, &s_regs, &size);
    nvs_close(h);
    if ((ESP_OK == rv) && (sizeof(s_regs) == size) && (REGS_VERSION == s_regs.version)) {
      return;
    }
  }
  ESP_LOGI(TAG, "No saved registers, using the defaults");
  memset(&s_regs, 0, sizeof(s_regs));
  regs_defaults();
}

static void
regs_save(void)
{
  nvs_handle_t h;
  s_save_pending   = 0;
  s_minmax_pending = 0;
  if (ESP_OK != nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h)) {
    ESP_LOGE(TAG, "Failed to open NVS");
    return;
  }
  if ((ESP_OK != nvs_set_blob(h, NVS_KEY_REGS, &s_regs, sizeof(s_regs))) || (ESP_OK != nvs_commit(h))) {
    ESP_LOGE(TAG, "Failed to save the registers");
  }
  nvs_close(h);
}

// Saved a little later, so a burst of register writes is one save
static void
regs_changed(void)
{
  s_save_pending = 1;
  s_save_time    = millis();
}

// A new lowest or highest reading: saved within a minute (they change often
// at first, and the flash should not be written for each one)
static void
minmax_changed(void)
{
  if (!s_minmax_pending) {
    s_minmax_pending = 1;
    s_minmax_time    = millis();
  }
}

// Copy the saved values the firmware keeps in its context
static void
regs_to_context(void)
{
  s_fw.zone    = s_regs.page0[REG0_ZONE];
  s_fw.subzone = s_regs.page0[REG0_SUBZONE];
  memcpy(s_fw.userId, s_regs.user_id, sizeof(s_fw.userId));
  s_fw.nickname = s_regs.nickname;
  if ((VILNIUS_TRANSPORT_WIFI == s_transport) && (NICKNAME_FREE == s_fw.nickname)) {
    // Level II has no nickname discovery; CLASS1.PROTOCOL register access uses this one
    s_fw.nickname = CONFIG_VILNIUS_WIFI_NICKNAME;
  }
}

// ****************************************************************************
//                                   Events
// ****************************************************************************

static int
send_event(uint16_t vscp_class, uint16_t vscp_type, uint8_t priority, const uint8_t *pdata, uint8_t size)
{
  vscp_event_t ev;
  memset(&ev, 0, sizeof(ev));

  // Not before the node has a nickname (Level I)
  if (!is_active()) {
    return VSCP_ERROR_NOT_SUPPORTED;
  }

  if (VSCP_ERROR_SUCCESS != vscp_frmw2_setup_event(&s_fw, &ev, size)) { // Header, GUID, time, data buffer
    return VSCP_ERROR_MEMORY;
  }
  ev.head       = (ev.head & ~VSCP_HEADER_PRIORITY_MASK) | (priority & VSCP_HEADER_PRIORITY_MASK);
  ev.vscp_class = vscp_class;
  ev.vscp_type  = vscp_type;
  if (size) {
    memcpy(ev.pdata, pdata, size);
  }
  int rv = s_fw.ops->send_event(&s_fw, &ev);
  free(ev.pdata);
  return rv;
}

// ****************************************************************************
//                                A/D channels
// ****************************************************************************

// The A/D value of a channel as it is used everywhere (registers, events,
// alarms, measurement): doubled when the A input is used (control bit 3)
static uint16_t
ad_value(int ch)
{
  uint16_t v = s_ad_raw[ch];
  if (s_regs.page0[REG0_CONTROL_CH0 + ch] & CTRL_AD_A_INPUT) {
    v = (uint16_t) (v * 2);
  }
  return v;
}

// Measurement: k * voltage + m, where voltage = A/D value * 5.0 / 1023, as
// on the CAN4VSCP Vilnius
static float
measurement(int ch)
{
  float k     = get_float(&s_regs.page1[REG1_K_CH0 + 4 * ch]);
  float m     = get_float(&s_regs.page1[REG1_M_CH0 + 4 * ch]);
  float volts = (float) ad_value(ch) * VILNIUS_AD_FULL_SCALE / (float) VILNIUS_AD_MAX;
  return k * volts + m;
}

// CLASS1.DATA, A/D value: integer coding, channel in the coding byte, the
// value as a 32-bit integer (MSB first)
static void
send_ad_event(int ch)
{
  uint16_t v      = ad_value(ch);
  uint8_t data[5] = { (uint8_t) (0x60 | ch), 0, 0, (uint8_t) (v >> 8), (uint8_t) (v & 0xff) };
  send_event(VSCP_CLASS1_DATA, VSCP_TYPE_DATA_AD, PRIO_EVENT, data, sizeof(data));
}

// The measurement event set on page 1: float coding (0b101), unit from the
// setting register (bits 3-4), channel; the value as a float (MSB first)
static void
send_measurement_event(int ch)
{
  uint8_t setting     = s_regs.page1[REG1_MEAS_SETTING_CH0 + 3 * ch];
  uint16_t vscp_class = s_regs.page1[REG1_MEAS_CLASS_CH0 + 3 * ch];
  if (setting & MEAS_SETTING_CLASS_BIT8) {
    vscp_class |= 0x100;
  }
  uint8_t vscp_type = s_regs.page1[REG1_MEAS_TYPE_CH0 + 3 * ch];

  uint8_t data[5];
  data[0] = (uint8_t) (0xa0 | (setting & MEAS_SETTING_UNIT_MASK) | ch);
  put_float(&data[1], measurement(ch));
  send_event(vscp_class, vscp_type, PRIO_EVENT, data, sizeof(data));
  s_meas_report_at[ch] = millis(); // A new period starts, as on the CAN4VSCP Vilnius
}

// CLASS1.ALARM, Alarm occurred: index (channel, bit 7 set for a high alarm),
// zone and subzone of the channel
static void
send_alarm_event(uint8_t index)
{
  int ch          = index & 0x03;
  uint8_t data[3] = { index, s_regs.page0[REG0_CH0_ZONE + 2 * ch], s_regs.page0[REG0_CH0_SUBZONE + 2 * ch] };
  send_event(VSCP_CLASS1_ALARM, VSCP_TYPE_ALARM_ALARM, PRIO_ALARM, data, sizeof(data));
}

// Read the four channels, and keep the lowest and highest values
static void
ad_sample(void)
{
  for (int ch = 0; ch < VILNIUS_AD_CHANNELS; ch++) {
    int mv = adc_input_read_mv(ch);
    if (mv < 0) {
      s_ad_ok[ch]  = 0; // No GPIO for the channel: reads 0, no lowest/highest, no alarms
      s_ad_raw[ch] = 0;
      continue;
    }
    // 0-5000 mV -> 0-1023, rounded
    uint32_t raw = ((uint32_t) mv * VILNIUS_AD_MAX + 2500u) / 5000u;
    s_ad_raw[ch] = (uint16_t) ((raw > VILNIUS_AD_MAX) ? VILNIUS_AD_MAX : raw);
    s_ad_ok[ch]  = 1;

    uint16_t v  = ad_value(ch);
    uint8_t *lo = &s_regs.page0[REG0_ABS_LOW_CH0 + 2 * ch];
    uint8_t *hi = &s_regs.page0[REG0_ABS_HIGH_CH0 + 2 * ch];
    if (v < get16(lo)) {
      put16(lo, v);
      minmax_changed();
    }
    if (v > get16(hi)) {
      put16(hi, v);
      minmax_changed();
    }
  }
}

/*
  Low and high alarms, as on the CAN4VSCP Vilnius: an alarm is sent once when
  the value goes under the low set point (over the high set point), and can be
  sent again when the value has gone back over the low set point + hysteresis
  (under the high set point - hysteresis).
*/
static void
alarm_check(void)
{
  for (int ch = 0; ch < VILNIUS_AD_CHANNELS; ch++) {
    uint8_t ctrl = s_regs.page0[REG0_CONTROL_CH0 + ch];
    int v        = ad_value(ch);
    int low      = get16(&s_regs.page0[REG0_ALARM_LOW_CH0 + 2 * ch]);
    int high     = get16(&s_regs.page0[REG0_ALARM_HIGH_CH0 + 2 * ch]);
    int hyst     = s_regs.page0[REG0_HYSTERESIS_CH0 + ch];

    if (!(ctrl & CTRL_AD_LOW_ALARM) || !s_ad_ok[ch]) {
      s_low_alarm[ch] = 0;
    }
    else if (!s_low_alarm[ch]) {
      if (v < low) {
        s_low_alarm[ch] = 1;
        s_fw.alarm_status |= VILNIUS_ALARM_LOW;
        ESP_LOGI(TAG, "Low alarm on channel %d (%d < %d)", ch, v, low);
        send_alarm_event((uint8_t) ch);
      }
    }
    else if (v > (low + hyst)) {
      s_low_alarm[ch] = 0;
    }

    if (!(ctrl & CTRL_AD_HIGH_ALARM) || !s_ad_ok[ch]) {
      s_high_alarm[ch] = 0;
    }
    else if (!s_high_alarm[ch]) {
      if (v > high) {
        s_high_alarm[ch] = 1;
        s_fw.alarm_status |= VILNIUS_ALARM_HIGH;
        ESP_LOGI(TAG, "High alarm on channel %d (%d > %d)", ch, v, high);
        send_alarm_event((uint8_t) (ch | VILNIUS_ALARM_INDEX_HIGH));
      }
    }
    else if (v < (high - hyst)) {
      s_high_alarm[ch] = 0;
    }
  }
}

// Periodic A/D value and measurement events. Interval 0 = off.
static void
report_work(uint32_t now)
{
  for (int ch = 0; ch < VILNIUS_AD_CHANNELS; ch++) {
    uint16_t interval = get16(&s_regs.page0[REG0_AD_REPORT_CH0 + 2 * ch]);
    if (!interval) {
      s_ad_report_at[ch] = now; // The first event comes one interval after it is set
    }
    else if ((now - s_ad_report_at[ch]) >= interval) {
      s_ad_report_at[ch] = now;
      send_ad_event(ch);
    }

    interval = get16(&s_regs.page0[REG0_MEAS_REPORT_CH0 + 2 * ch]);
    if (!interval) {
      s_meas_report_at[ch] = now;
    }
    else if ((now - s_meas_report_at[ch]) >= interval) {
      send_measurement_event(ch); // Restarts the period
    }
  }
}

// ****************************************************************************
//                               I/O channels
// ****************************************************************************

static int
io_is_input(int ch)
{
  return (s_regs.page0[REG0_CONTROL_IO] & (CTRL_IO0_INPUT << ch)) ? 1 : 0;
}

static int
io_read_pin(int ch)
{
  return (s_io_gpio[ch] >= 0) ? (gpio_get_level(s_io_gpio[ch]) ? 1 : 0) : 0;
}

// Set up the GPIO of an I/O channel for its direction (I/O control register).
// An output drives the latched value.
static void
io_apply_direction(int ch)
{
  int gpio = s_io_gpio[ch];
  if (gpio < 0) {
    return;
  }
  gpio_config_t io_conf = {
    .pin_bit_mask = 1ULL << gpio,
#ifdef CONFIG_VILNIUS_IO_INPUT_PULLUP
    .pull_up_en = GPIO_PULLUP_ENABLE,
#else
    .pull_up_en = GPIO_PULLUP_DISABLE,
#endif
    .pull_down_en = GPIO_PULLDOWN_DISABLE,
    .intr_type    = GPIO_INTR_DISABLE,
  };
  if (io_is_input(ch)) {
    io_conf.mode = GPIO_MODE_INPUT;
    gpio_config(&io_conf);
    // The input state starts from the level now: no event for it
    int level  = io_read_pin(ch);
    uint8_t bit = (uint8_t) (1u << ch);
    s_io_in    = level ? (s_io_in | bit) : (s_io_in & ~bit);
    s_io_raw   = level ? (s_io_raw | bit) : (s_io_raw & ~bit);
    s_io_count[ch] = 0;
  }
  else {
    gpio_set_level(gpio, (s_io_latch >> ch) & 1); // Before it is driven
    io_conf.mode = GPIO_MODE_INPUT_OUTPUT;
    gpio_config(&io_conf);
    gpio_set_level(gpio, (s_io_latch >> ch) & 1);
  }
}

// Set the output latch of an I/O channel; drives the pin if it is an output
static void
io_set(int ch, int on)
{
  uint8_t bit = (uint8_t) (1u << ch);
  s_io_latch  = on ? (s_io_latch | bit) : (s_io_latch & ~bit);
  if (!io_is_input(ch) && (s_io_gpio[ch] >= 0)) {
    gpio_set_level(s_io_gpio[ch], on ? 1 : 0);
  }
}

// I/O state register (80): bit n = I/O n. An input gives the pin level, an
// output the value it is set to.
static uint8_t
io_state(void)
{
  uint8_t state = 0;
  for (int ch = 0; ch < VILNIUS_IO_CHANNELS; ch++) {
    int on = io_is_input(ch) ? io_read_pin(ch) : ((s_io_latch >> ch) & 1);
    if (on) {
      state |= (uint8_t) (1u << ch);
    }
  }
  return state;
}

// CLASS1.INFORMATION On/Off, or CLASS1.CONTROL TurnOn/TurnOff (I/O control
// bit 6/7), with the channel and its zone and subzone
static void
send_io_event(int ch, int on)
{
  uint8_t data[3] = { (uint8_t) ch, s_regs.page0[REG0_IO0_ZONE + 2 * ch], s_regs.page0[REG0_IO0_SUBZONE + 2 * ch] };
  if (s_regs.page0[REG0_CONTROL_IO] & (CTRL_IO0_TURNONOFF << ch)) {
    send_event(VSCP_CLASS1_CONTROL,
               on ? VSCP_TYPE_CONTROL_TURNON : VSCP_TYPE_CONTROL_TURNOFF,
               PRIO_EVENT,
               data,
               sizeof(data));
  }
  else {
    send_event(VSCP_CLASS1_INFORMATION,
               on ? VSCP_TYPE_INFORMATION_ON : VSCP_TYPE_INFORMATION_OFF,
               PRIO_EVENT,
               data,
               sizeof(data));
  }
}

// Poll the inputs (debounced) and send an event on a change, if enabled
static void
io_poll(void)
{
  for (int ch = 0; ch < VILNIUS_IO_CHANNELS; ch++) {
    if (!io_is_input(ch) || (s_io_gpio[ch] < 0)) {
      continue;
    }
    uint8_t bit = (uint8_t) (1u << ch);
    int level   = io_read_pin(ch);
    if (level != ((s_io_raw & bit) ? 1 : 0)) {
      s_io_raw       = level ? (s_io_raw | bit) : (s_io_raw & ~bit);
      s_io_count[ch] = 0;
      continue;
    }
    if (s_io_count[ch] < IO_DEBOUNCE) {
      s_io_count[ch]++;
    }
    if ((s_io_count[ch] >= IO_DEBOUNCE) && (level != ((s_io_in & bit) ? 1 : 0))) {
      s_io_in = level ? (s_io_in | bit) : (s_io_in & ~bit);
      ESP_LOGI(TAG, "I/O %d input %s", ch, level ? "high" : "low");
      if (s_regs.page0[REG0_CONTROL_IO] & (CTRL_IO0_EVENT << ch)) {
        send_io_event(ch, level);
      }
    }
  }
}

static void
io_init(void)
{
  s_io_latch = 0; // Outputs low at start, as on the CAN4VSCP Vilnius
  s_io_in = s_io_raw = 0;
  for (int ch = 0; ch < VILNIUS_IO_CHANNELS; ch++) {
    io_apply_direction(ch);
  }
}

// ****************************************************************************
//                               Status reports
// ****************************************************************************

/*
  CLASS1.CONTROL, Sync and the STATUS/STATUSALL actions.

  index: high nibble what to report (0 = A/D values, 1 = measurements,
  2 = I/O state, 0xF = all of them), low nibble the channels (bit 0 = channel
  0 ...). zone/subzone: the module zone/subzone, or 255 for all.
*/
static void
handle_sync(uint8_t index, uint8_t zone, uint8_t subzone)
{
  if ((255 != zone) && (zone != s_regs.page0[REG0_ZONE])) {
    return;
  }
  if ((255 != subzone) && (subzone != s_regs.page0[REG0_SUBZONE])) {
    return;
  }

  uint8_t type     = index >> 4;
  uint8_t channels = index & 0x0f;

  if ((SYNC_TYPE_AD == type) || (SYNC_TYPE_ALL == type)) {
    for (int ch = 0; ch < VILNIUS_AD_CHANNELS; ch++) {
      if (channels & (1u << ch)) {
        send_ad_event(ch);
      }
    }
  }
  if ((SYNC_TYPE_MEASUREMENT == type) || (SYNC_TYPE_ALL == type)) {
    for (int ch = 0; ch < VILNIUS_AD_CHANNELS; ch++) {
      if (channels & (1u << ch)) {
        send_measurement_event(ch);
      }
    }
  }
  if ((SYNC_TYPE_IO == type) || (SYNC_TYPE_ALL == type)) {
    // CLASS1.DATA, I/O value: integer coding, 16-bit value (bit n = I/O n)
    uint8_t data[3] = { 0x60, 0, io_state() };
    send_event(VSCP_CLASS1_DATA, VSCP_TYPE_DATA_IO, PRIO_EVENT, data, sizeof(data));
  }
}

// ****************************************************************************
//                              Decision matrix
// ****************************************************************************

static void
dm_action(uint8_t action, uint8_t param)
{
  switch (action) {
    case VILNIUS_ACTION_SET:
    case VILNIUS_ACTION_CLR:
    case VILNIUS_ACTION_TOGGLE:
      // Parameter: bit 0 = I/O 0, bit 1 = I/O 1
      for (int ch = 0; ch < VILNIUS_IO_CHANNELS; ch++) {
        if (!(param & (1u << ch))) {
          continue;
        }
        int on = (VILNIUS_ACTION_SET == action)   ? 1
                 : (VILNIUS_ACTION_CLR == action) ? 0
                                                  : !((s_io_latch >> ch) & 1);
        ESP_LOGI(TAG, "Decision matrix: I/O %d %s", ch, on ? "high" : "low");
        io_set(ch, on);
      }
      break;
    case VILNIUS_ACTION_STATUS:
      handle_sync(param, 255, 255); // The module zone/subzone
      break;
    case VILNIUS_ACTION_STATUSALL:
      handle_sync(0xff, 255, 255);
      break;
    case VILNIUS_ACTION_NOOP:
    default:
      break; // Unknown actions do nothing
  }
}

/*
  Run an event through the decision matrix (four Level I rows on page 2) and
  answer CLASS1.CONTROL, Sync. Level II events in CLASS2.LEVEL1 (512-1023,
  16 bytes of GUID first in the data) are taken as the Level I event they
  carry.
*/
static void
app_feed(const vscp_event_t *pev)
{
  if ((NULL == pev) || !is_active()) {
    return;
  }

  uint16_t vscp_class  = pev->vscp_class;
  const uint8_t *pdata = pev->pdata;
  uint16_t size        = pev->sizeData;

  if ((vscp_class >= VSCP_CLASS2_LEVEL1_PROTOCOL) && (vscp_class < VSCP_CLASS2_PROTOCOL)) {
    if ((size < 16) || (NULL == pdata)) {
      return;
    }
    vscp_class -= VSCP_CLASS2_LEVEL1_PROTOCOL;
    pdata += 16;
    size -= 16;
  }
  else if (vscp_class >= VSCP_CLASS2_LEVEL1_PROTOCOL) {
    return; // Level II classes can not be matched by Level I rows
  }

  // Protocol events are not for the decision matrix
  if (VSCP_CLASS1_PROTOCOL == vscp_class) {
    return;
  }
  if ((size > 0) && (NULL == pdata)) {
    return;
  }

  for (int row = 0; row < VILNIUS_DM_ROWS; row++) {
    const uint8_t *p = &s_regs.dm[row * VILNIUS_DM_ROW_SIZE];
    uint8_t flags    = p[VSCP_LEVEL1_DM_POS_FLAGS];

    if (!(flags & VSCP_LEVEL1_DM_FLAG_ENABLED)) {
      continue;
    }
    // Originating address: the nickname of the sender (GUID LSB)
    if ((flags & VSCP_LEVEL1_DM_FLAG_CHECK_OADDR) && (pev->GUID[15] != p[VSCP_LEVEL1_DM_POS_OADDR])) {
      continue;
    }
    // Zone (byte 1) and subzone (byte 2) of the event: the module zone and
    // subzone, or 255 (all)
    if (flags & VSCP_LEVEL1_DM_FLAG_CHECK_ZONE) {
      if ((size < 2) || ((255 != pdata[1]) && (pdata[1] != s_regs.page0[REG0_ZONE]))) {
        continue;
      }
    }
    if (flags & VSCP_LEVEL1_DM_FLAG_CHECK_SUBZONE) {
      if ((size < 3) || ((255 != pdata[2]) && (pdata[2] != s_regs.page0[REG0_SUBZONE]))) {
        continue;
      }
    }

    uint16_t class_mask =
      (uint16_t) (p[VSCP_LEVEL1_DM_POS_CLASSMASK] | ((flags & VSCP_LEVEL1_DM_FLAG_CLASS_MASK) ? 0x100 : 0));
    uint16_t class_filter =
      (uint16_t) (p[VSCP_LEVEL1_DM_POS_CLASSFILTER] | ((flags & VSCP_LEVEL1_DM_FLAG_CLASS_FILTER) ? 0x100 : 0));
    uint8_t type_mask   = p[VSCP_LEVEL1_DM_POS_TYPEMASK];
    uint8_t type_filter = p[VSCP_LEVEL1_DM_POS_TYPEFILTER];

    if (((class_filter ^ vscp_class) & class_mask) || ((type_filter ^ (pev->vscp_type & 0xff)) & type_mask)) {
      continue;
    }

    dm_action(p[VSCP_LEVEL1_DM_POS_ACTION], p[VSCP_LEVEL1_DM_POS_ACTIONPARAM]);
  }

  // CLASS1.CONTROL, Sync: sensor index, zone, subzone
  if ((VSCP_CLASS1_CONTROL == vscp_class) && (VSCP_TYPE_CONTROL_SYNC == pev->vscp_type) && (size >= 3)) {
    handle_sync(pdata[0], pdata[1], pdata[2]);
  }
}

// ****************************************************************************
//                               Application work
// ****************************************************************************

static void
app_work(void)
{
  uint32_t now = millis();

  if ((now - s_sample_at) >= VILNIUS_SAMPLE_MS) {
    s_sample_at = now;
    ad_sample();
    io_poll();
    if (is_active()) {
      alarm_check();
    }
  }

  if (is_active()) {
    report_work(now);
  }
}

// ****************************************************************************
//                         Status LED and init button
// ****************************************************************************

static void
led_set(int on)
{
#if CONFIG_VILNIUS_STATUS_LED_GPIO >= 0
#ifdef CONFIG_VILNIUS_STATUS_LED_ACTIVE_HIGH
  gpio_set_level(CONFIG_VILNIUS_STATUS_LED_GPIO, on ? 1 : 0);
#else
  gpio_set_level(CONFIG_VILNIUS_STATUS_LED_GPIO, on ? 0 : 1);
#endif
#else
  (void) on;
#endif
}

static void
led_work(int button_long)
{
  uint32_t now = millis();
  uint32_t period;

  if (button_long) {
    period = 50; // The button has been held long enough to change transport
  }
  else if (VILNIUS_TRANSPORT_CAN == s_transport) {
    if (FRMW2_STATE_ACTIVE == s_fw.state) {
      led_set(1);
      return;
    }
    if (FRMW2_STATE_ERROR == s_fw.state) {
      led_set(0);
      return;
    }
    period = 100; // Nickname discovery
  }
  else {
    if (s_ip_addr) {
      led_set(1);
      return;
    }
    period = 500; // Connecting to Wi-Fi
  }
  led_set((now / period) & 1);
}

// Restart with the other transport
static void
toggle_transport(void)
{
  s_regs.page0[REG0_TRANSPORT] =
    (VILNIUS_TRANSPORT_CAN == s_regs.page0[REG0_TRANSPORT]) ? VILNIUS_TRANSPORT_WIFI : VILNIUS_TRANSPORT_CAN;
  ESP_LOGW(TAG,
           "Transport changed to %s",
           (VILNIUS_TRANSPORT_CAN == s_regs.page0[REG0_TRANSPORT]) ? "CAN" : "Wi-Fi");
  regs_changed();
  vscp_core_request_restart();
}

// Polled and debounced. Pressed = low.
static int
button_work(void)
{
  static int stable = 0, last = 0, count = 0;
  static uint32_t pressed_at = 0;
  static uint32_t polled_at  = 0;

  uint32_t now = millis();
  if ((now - polled_at) < 5) { // Polled every 5 ms (the core loop runs every millisecond)
    return stable && ((now - pressed_at) >= VILNIUS_BUTTON_TRANSPORT_MS);
  }
  polled_at = now;

  int pressed = (0 == gpio_get_level(CONFIG_VILNIUS_INIT_BUTTON_GPIO));
  if (pressed != last) {
    last  = pressed;
    count = 0;
  }
  else if ((pressed != stable) && (++count >= 3)) {
    stable = pressed;
    if (pressed) {
      pressed_at = now;
    }
    else {
      uint32_t held = now - pressed_at;
      if (held >= VILNIUS_BUTTON_TRANSPORT_MS) {
        toggle_transport();
      }
      else if (held >= VILNIUS_BUTTON_NICKNAME_MS) {
        if (VILNIUS_TRANSPORT_CAN == s_transport) {
          // As on the CAN4VSCP modules: drop the nickname and find a new one
          ESP_LOGI(TAG, "Init button: new nickname discovery");
          s_fw.nickname = NICKNAME_FREE;
          vscp_frmw2_init(&s_fw);
        }
        else {
          ESP_LOGI(TAG, "Init button: no nickname discovery on Wi-Fi");
        }
      }
    }
  }
  return stable && ((now - pressed_at) >= VILNIUS_BUTTON_TRANSPORT_MS);
}

// ****************************************************************************
//                         Level II firmware callbacks
// ****************************************************************************

static uint32_t
cb_get_milliseconds(vscp_frmw2_firmware_context_t *pctx)
{
  return millis();
}

static uint64_t
cb_get_timestamp(vscp_frmw2_firmware_context_t *pctx)
{
  return (uint64_t) esp_timer_get_time(); // Microseconds (used for short delays)
}

// An event from the node: give it to the transport(s) (they copy it)
static int
cb_send_event(vscp_frmw2_firmware_context_t *pctx, vscp_event_t *pev)
{
  if (NULL == pev) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  if (VILNIUS_TRANSPORT_CAN == s_transport) {
    return can_transport_send_event(pev);
  }
  link_server_send_event(pev);
  udp_transport_send_event(pev);
  mqtt_transport_send_event(pev);
  return VSCP_ERROR_SUCCESS;
}

// Not used: the decision matrix is run by app_feed (pDm is NULL in the context)
static int
cb_dm_action(vscp_frmw2_firmware_context_t *pctx, const vscp_event_t *pev, uint8_t action, const uint8_t *pparam)
{
  return VSCP_ERROR_SUCCESS;
}

static int
cb_segment_ctrl_heartbeat(vscp_frmw2_firmware_context_t *pctx, uint16_t segcrc, uint32_t time)
{
  return VSCP_ERROR_SUCCESS; // Not used on this node
}

static int
cb_report_events_of_interest(vscp_frmw2_firmware_context_t *pctx)
{
  return VSCP_ERROR_SUCCESS; // Interested in all events
}

static int
cb_set_event_time(vscp_frmw2_firmware_context_t *pctx, vscp_event_t *pev)
{
  if (NULL == pev) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  pev->head |= VSCP_HEADER16_FRAME_VERSION_UNIX_NS;
  pev->timestamp_ns = vscp_core_timestamp_ns();
  return VSCP_ERROR_SUCCESS;
}

static int
cb_get_ip_addr(vscp_frmw2_firmware_context_t *pctx, uint8_t *ip, uint8_t size)
{
  if ((NULL == ip) || (size < 4)) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  memset(ip, 0, size);
  uint32_t addr = s_ip_addr;
  memcpy(ip, &addr, 4); // Network byte order
  return addr ? VSCP_ERROR_SUCCESS : VSCP_ERROR_ERROR;
}

// Level II clients can also use a flat address: page * 256 + register
static void
reg_address(uint16_t *ppage, uint32_t *preg)
{
  if (*preg > 0xff) {
    *ppage = (uint16_t) (*preg >> 8);
    *preg &= 0xff;
  }
}

static int
cb_read_reg(vscp_frmw2_firmware_context_t *pctx, uint16_t page, uint32_t reg, uint8_t *pval)
{
  if (NULL == pval) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  reg_address(&page, &reg);
  *pval = 0;

  if (reg >= 0x80) {
    return VSCP_ERROR_INDEX_OOB;
  }

  if (0 == page) {
    if ((reg >= REG0_AD_VALUE_CH0) && (reg < REG0_AD_REPORT_CH0)) {
      uint16_t v = ad_value((int) (reg - REG0_AD_VALUE_CH0) / 2);
      *pval      = ((reg - REG0_AD_VALUE_CH0) & 1) ? (uint8_t) (v & 0xff) : (uint8_t) (v >> 8);
    }
    else if (REG0_IO_STATE == reg) {
      *pval = io_state();
    }
    else if (reg < REG0_COUNT) {
      *pval = s_regs.page0[reg];
    }
    // 82-127 reserved, read 0
    return VSCP_ERROR_SUCCESS;
  }

  if (1 == page) {
    if (reg < REG1_SAVED_COUNT) {
      *pval = s_regs.page1[reg];
    }
    else if (reg < REG1_COUNT) {
      // Measurement, float MSB first, calculated when it is read
      uint8_t buf[4];
      int ch = (int) (reg - REG1_MEAS_VALUE_CH0) / 4;
      put_float(buf, measurement(ch));
      *pval = buf[(reg - REG1_MEAS_VALUE_CH0) % 4];
    }
    // 60-127 reserved, read 0
    return VSCP_ERROR_SUCCESS;
  }

  if (VILNIUS_DM_PAGE == page) {
    if (reg < REG2_DM_COUNT) {
      *pval = s_regs.dm[reg];
    }
    // 32-127 reserved, read 0
    return VSCP_ERROR_SUCCESS;
  }

  return VSCP_ERROR_INDEX_OOB;
}

static int
cb_write_reg(vscp_frmw2_firmware_context_t *pctx, uint16_t page, uint32_t reg, uint8_t val)
{
  reg_address(&page, &reg);

  if (reg >= 0x80) {
    return VSCP_ERROR_INDEX_OOB;
  }

  if (VILNIUS_DM_PAGE == page) {
    if (reg >= REG2_DM_COUNT) {
      return VSCP_ERROR_PARAMETER; // Reserved, read only
    }
    s_regs.dm[reg] = val;
    regs_changed();
    return VSCP_ERROR_SUCCESS;
  }

  if (1 == page) {
    if (reg >= REG1_SAVED_COUNT) {
      return VSCP_ERROR_PARAMETER; // Measurement values (read only) and reserved
    }
    s_regs.page1[reg] = val;
    regs_changed();
    return VSCP_ERROR_SUCCESS;
  }

  if (0 != page) {
    return VSCP_ERROR_INDEX_OOB;
  }

  if (REG0_ZONE == reg) {
    s_regs.page0[reg] = pctx->zone = val;
  }
  else if (REG0_SUBZONE == reg) {
    s_regs.page0[reg] = pctx->subzone = val;
  }
  else if ((reg >= REG0_AD_VALUE_CH0) && (reg < REG0_AD_REPORT_CH0)) {
    return VSCP_ERROR_PARAMETER; // A/D values, read only
  }
  else if (REG0_CONTROL_IO == reg) {
    uint8_t old       = s_regs.page0[reg];
    s_regs.page0[reg] = val;
    for (int ch = 0; ch < VILNIUS_IO_CHANNELS; ch++) {
      if ((old ^ val) & (CTRL_IO0_INPUT << ch)) {
        io_apply_direction(ch); // Direction changed
      }
    }
  }
  else if (REG0_IO_STATE == reg) {
    // Set the outputs (bit 0 = I/O 0, bit 1 = I/O 1). Not saved, no events.
    for (int ch = 0; ch < VILNIUS_IO_CHANNELS; ch++) {
      io_set(ch, (val >> ch) & 1);
    }
    return VSCP_ERROR_SUCCESS;
  }
  else if (REG0_TRANSPORT == reg) {
    if (val > VILNIUS_TRANSPORT_WIFI) {
      return VSCP_ERROR_PARAMETER;
    }
    s_regs.page0[reg] = val; // Used after the next restart
  }
  else if (reg < REG0_PAGE0_END) {
    // Zones, control registers, report intervals, alarm set points,
    // hysteresis, lowest/highest values (written to start them over)
    s_regs.page0[reg] = val;
  }
  else {
    return VSCP_ERROR_PARAMETER; // 82-127 reserved, read only
  }
  regs_changed();
  return VSCP_ERROR_SUCCESS;
}

// The firmware keeps the user id and nickname in its context; save them
static int
cb_stdreg_change(vscp_frmw2_firmware_context_t *pctx, uint32_t stdreg)
{
  if (VSCP_STD_REGISTER_USER_ID == stdreg) {
    memcpy(s_regs.user_id, pctx->userId, sizeof(s_regs.user_id));
    regs_changed();
  }
  else if ((VSCP_STD_REGISTER_NICKNAME_ID_LSB == stdreg) || (VSCP_STD_REGISTER_NICKNAME_ID_MSB == stdreg)) {
    s_regs.nickname = pctx->nickname;
    regs_changed();
  }
  return VSCP_ERROR_SUCCESS;
}

static int
cb_restore_defaults(vscp_frmw2_firmware_context_t *pctx)
{
  ESP_LOGI(TAG, "Restoring the defaults");
  regs_defaults(); // Keeps nickname and transport
  pctx->zone    = s_regs.page0[REG0_ZONE];
  pctx->subzone = s_regs.page0[REG0_SUBZONE];
  memcpy(pctx->userId, s_regs.user_id, sizeof(pctx->userId));
  memset(s_low_alarm, 0, sizeof(s_low_alarm));
  memset(s_high_alarm, 0, sizeof(s_high_alarm));
  io_init(); // Both I/O channels outputs, low
  regs_changed();
  return VSCP_ERROR_SUCCESS;
}

static void
cb_enter_bootloader(vscp_frmw2_firmware_context_t *pctx)
{
  // No VSCP bootloader. Firmware is updated over USB/serial (idf.py flash).
}

static void
cb_reset(vscp_frmw2_firmware_context_t *pctx)
{
  vscp_core_request_restart();
}

static void
cb_feed_watchdog(vscp_frmw2_firmware_context_t *pctx)
{
  vTaskDelay(1); // Long waits in the firmware (drop nickname delay) must not starve the idle task
}

static const vscp_frmw2_ops_t s_fw_ops = {
  .get_milliseconds          = cb_get_milliseconds,
  .get_timestamp             = cb_get_timestamp,
  .send_event                = cb_send_event,
  .dm_action                 = cb_dm_action,
  .segment_ctrl_heartbeat    = cb_segment_ctrl_heartbeat,
  .report_events_of_interest = cb_report_events_of_interest,
  .set_event_time            = cb_set_event_time,
  .get_ip_addr               = cb_get_ip_addr,
  .read_reg                  = cb_read_reg,
  .write_reg                 = cb_write_reg,
  .stdreg_change             = cb_stdreg_change,
  .restore_defaults          = cb_restore_defaults,
  .enter_bootloader          = cb_enter_bootloader,
  .reset                     = cb_reset,
  .feed_watchdog             = cb_feed_watchdog,
};

// ****************************************************************************
//                                 Core task
// ****************************************************************************

// One turn of the core task: an event (or a timeout), the A/D and I/O work,
// LED, button and saving
static void
core_work(vscp_event_t *pev)
{
  static uint32_t ip = 0;

  // IP address for the capabilities event: IPv4 in the first four bytes,
  // MSB first, the rest zero (as the VSCP daemon does)
  if (ip != s_ip_addr) {
    ip = s_ip_addr;
    memset(s_fw.ipaddr, 0, sizeof(s_fw.ipaddr));
    memcpy(s_fw.ipaddr, (const void *) &ip, 4); // Network byte order is MSB first
  }

  // Protocol events (register read/write, ...), nickname discovery timing,
  // heartbeat and capabilities
  vscp_frmw2_work(&s_fw, pev);
  // The Vilnius decision matrix and Sync
  app_feed(pev);

  // The firmware can change the nickname without telling (drop nickname)
  if ((VILNIUS_TRANSPORT_CAN == s_transport) && (s_fw.nickname != s_regs.nickname)) {
    s_regs.nickname = s_fw.nickname;
    regs_changed();
  }
  // On Wi-Fi a dropped nickname is never found again: take the saved or
  // configured one back, so CLASS1.PROTOCOL register access keeps working
  if ((VILNIUS_TRANSPORT_WIFI == s_transport) && (NICKNAME_FREE == s_fw.nickname)) {
    regs_to_context();
  }

  app_work();
  led_work(button_work());

  // * * * Save changed registers * * *
  uint32_t now = millis();
  if ((s_save_pending && ((now - s_save_time) >= VILNIUS_SAVE_DELAY_MS)) ||
      (s_minmax_pending && ((now - s_minmax_time) >= VILNIUS_SAVE_MINMAX_MS))) {
    regs_save();
  }
}

static void
core_task(void *arg)
{
  for (;;) {
    vscp_event_t *pev = NULL;
    if (pdTRUE != xQueueReceive(s_queue, &pev, pdMS_TO_TICKS(CORE_LOOP_MS))) {
      pev = NULL;
    }
    core_work(pev);
    if (NULL != pev) {
      vscp_fwhlp_deleteEvent(&pev);
    }

    if (s_restart_requested) {
      if (s_save_pending || s_minmax_pending) {
        regs_save();
      }
      ESP_LOGI(TAG, "Restarting");
      vTaskDelay(pdMS_TO_TICKS(200)); // Let replies go out
      esp_restart();
    }
  }
}

int
vscp_core_init(void)
{
  regs_load();
  s_transport =
    (VILNIUS_TRANSPORT_WIFI == s_regs.page0[REG0_TRANSPORT]) ? VILNIUS_TRANSPORT_WIFI : VILNIUS_TRANSPORT_CAN;
  return s_transport;
}

void
vscp_core_start(const uint8_t *guid)
{
  // Status LED
#if CONFIG_VILNIUS_STATUS_LED_GPIO >= 0
  gpio_reset_pin(CONFIG_VILNIUS_STATUS_LED_GPIO);
  gpio_set_direction(CONFIG_VILNIUS_STATUS_LED_GPIO, GPIO_MODE_OUTPUT);
  led_set(0);
#endif

  // Init button (pressed = low)
  gpio_reset_pin(CONFIG_VILNIUS_INIT_BUTTON_GPIO);
  gpio_set_direction(CONFIG_VILNIUS_INIT_BUTTON_GPIO, GPIO_MODE_INPUT);
  gpio_set_pull_mode(CONFIG_VILNIUS_INIT_BUTTON_GPIO, GPIO_PULLUP_ONLY);

  // A/D channels and I/O. The I/O directions come from the saved I/O
  // control register (the CAN4VSCP Vilnius started with both as outputs).
  if (0 != adc_input_init()) {
    ESP_LOGE(TAG, "The A/D channels could not be set up");
  }
  memset(s_ad_raw, 0, sizeof(s_ad_raw));
  memset(s_ad_ok, 0, sizeof(s_ad_ok));
  memset(s_low_alarm, 0, sizeof(s_low_alarm));
  memset(s_high_alarm, 0, sizeof(s_high_alarm));
  io_init();

  // VSCP firmware: Level I on CAN, Level II on Wi-Fi
  memset(&s_fw, 0, sizeof(s_fw));
  s_fw.level                  = (VILNIUS_TRANSPORT_CAN == s_transport) ? VSCP_LEVEL1 : VSCP_LEVEL2;
  s_fw.state                  = FRMW2_STATE_NONE;
  s_fw.probe_timeout          = VSCP_FRMW2_UNASSIGNED;
  s_fw.probe_timeout_count    = VSCP_FRMW2_UNASSIGNED;
  s_fw.bEnableErrorReporting  = 1;
  s_fw.bInterestedInAllEvents = 1;
  s_fw.bDmLevel1Rows          = 1; // Level I (8 byte) decision matrix rows, as in the MDF
  s_fw.interval_heartbeat     = 60000;
  s_fw.interval_caps          = 60000;
  // The decision matrix is run by app_feed. The firmware only reports where
  // it is (GET_MATRIX_INFO): 4 rows on page 2 at register 0 (Level I), or at
  // the flat address 0x200 (Level II, which has no page in the reply).
  s_fw.pDm       = NULL;
  s_fw.nDmRows   = VILNIUS_DM_ROWS;
  s_fw.sizeDmRow = VILNIUS_DM_ROW_SIZE;
  if (VILNIUS_TRANSPORT_CAN == s_transport) {
    s_fw.regOffsetDm = REG2_DM;
    s_fw.pageDm      = VILNIUS_DM_PAGE;
  }
  else {
    s_fw.regOffsetDm = VILNIUS_DM_FLAT_ADDR;
    s_fw.pageDm      = 0;
  }
  s_fw.high_end_srv_port          = 9598;
  s_fw.vscp_major_version         = 1;
  s_fw.vscp_minor_version         = 6;
  s_fw.manufacturerId             = 0;
  s_fw.manufacturerSubId          = 0;
  s_fw.firmware_major_version     = THIS_FIRMWARE_MAJOR_VERSION;
  s_fw.firmware_minor_version     = THIS_FIRMWARE_MINOR_VERSION;
  s_fw.firmware_sub_minor_version = THIS_FIRMWARE_RELEASE_VERSION;
  s_fw.bootloader_algorithm       = VSCP_BOOTLOADER_NONE15; // No bootloader (0xff)
  s_fw.standard_device_family     = 0;
  s_fw.standard_device_type       = 0;
  s_fw.firmware_device_code       = 0;
  memcpy(s_fw.guid, guid, 16);
  // Up to 32 characters, zero filled (not terminated when it is 32 long)
  size_t url_len = strlen(CONFIG_VILNIUS_MDF_URL);
  memcpy(s_fw.mdfurl, CONFIG_VILNIUS_MDF_URL, (url_len < sizeof(s_fw.mdfurl)) ? url_len : sizeof(s_fw.mdfurl));
  strncpy((char *) s_fw.deviceName, THIS_FIRMWARE_DEVICE_NAME, sizeof(s_fw.deviceName) - 1);
  s_fw.ops = &s_fw_ops;
  regs_to_context();

  crcInit(); // Frame CRCs (UDP/multicast)

  s_sample_at = millis();
  for (int ch = 0; ch < VILNIUS_AD_CHANNELS; ch++) {
    s_ad_report_at[ch] = s_meas_report_at[ch] = s_sample_at;
  }
  ad_sample(); // A first reading before the registers can be read

  s_queue = xQueueCreate(CORE_QUEUE_SIZE, sizeof(vscp_event_t *));
  if (VSCP_ERROR_SUCCESS != vscp_frmw2_init(&s_fw)) {
    ESP_LOGE(TAG, "Failed to start the VSCP firmware");
  }
  ESP_LOGI(TAG,
           "VSCP %s node, nickname 0x%04x",
           (VILNIUS_TRANSPORT_CAN == s_transport) ? "Level I (CAN)" : "Level II (Wi-Fi)",
           s_fw.nickname);
  xTaskCreate(core_task, "vscp-core", CORE_TASK_STACK, NULL, CORE_TASK_PRIORITY, NULL);
}
