// Host test of vilnius.c: register map (three pages), A/D channels,
// measurements, alarms, I/O, Sync, decision matrix, protocol access.
#include "vilnius.c"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// ---------------------------------------------------------------- stubs
static int g_level[64];
static int64_t g_now_us = 1000000;
int gpio_set_level(int p, int l) { g_level[p] = l; return 0; }
int gpio_get_level(int p) { return (p == CONFIG_VILNIUS_INIT_BUTTON_GPIO) ? 1 : g_level[p]; }
static int g_gpio_mode[64];
int gpio_config(const gpio_config_t *c) { for (int i = 0; i < 64; i++) if (c->pin_bit_mask & (1ull << i)) g_gpio_mode[i] = c->mode; return 0; }
int gpio_reset_pin(int p) { return 0; }
int gpio_set_direction(int p, int m) { return 0; }
int gpio_set_pull_mode(int p, int m) { return 0; }
int64_t esp_timer_get_time(void) { return g_now_us += 1; } // Moves on: the firmware busy-waits on it
void esp_restart(void) {}
QueueHandle_t xQueueCreate(int n, int sz) { return (void *) 1; }
BaseType_t xQueueSend(QueueHandle_t q, const void *p, TickType_t t) { return pdFALSE; }
BaseType_t xQueueReceive(QueueHandle_t q, void *p, TickType_t t) { return pdFALSE; }
int xTaskCreate(void (*f)(void *), const char *n, int s, void *a, int p, void *h) { return 1; }
void vTaskDelay(TickType_t t) {}

// A/D inputs: millivolts at the module input, -1 = no GPIO
static int g_mv[4];
int adc_input_init(void) { return 0; }
int adc_input_read_mv(int ch) { return g_mv[ch]; }

// NVS: one saved blob, so a restart can be tested
static uint8_t g_nvs[512];
static size_t g_nvs_len;
static int g_nvs_saves;
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h) { return 0; }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *k, void *v, size_t *len)
{
  if (!g_nvs_len) return 1;
  memcpy(v, g_nvs, g_nvs_len); *len = g_nvs_len; return 0;
}
esp_err_t nvs_set_blob(nvs_handle_t h, const char *k, const void *v, size_t len) { memcpy(g_nvs, v, len); g_nvs_len = len; g_nvs_saves++; return 0; }
esp_err_t nvs_commit(nvs_handle_t h) { return 0; }
void nvs_close(nvs_handle_t h) {}

typedef struct { uint16_t cls, type; uint8_t prio; uint8_t n; uint8_t d[32]; } rec_t;
static rec_t g_ev[128];
static int g_nev;
void link_server_send_event(const vscp_event_t *pev)
{
  rec_t *r = &g_ev[g_nev++ % 128];
  r->cls = pev->vscp_class; r->type = pev->vscp_type; r->n = (uint8_t) pev->sizeData;
  r->prio = (uint8_t) ((pev->head & VSCP_HEADER_PRIORITY_MASK) >> 5);
  memcpy(r->d, pev->pdata, pev->sizeData > 32 ? 32 : pev->sizeData);
}
void udp_transport_send_event(const vscp_event_t *pev) {}
void mqtt_transport_send_event(const vscp_event_t *pev) {}
int can_transport_send_event(const vscp_event_t *pev) { link_server_send_event(pev); return 0; }

// ---------------------------------------------------------------- helpers
static int g_fail, g_pass;
#define CHECK(c, ...) do { if (c) g_pass++; else { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void clear(void) { g_nev = 0; }
static int count(uint16_t cls, uint16_t type) { int n = 0; for (int i = 0; i < g_nev; i++) if (g_ev[i].cls == cls && g_ev[i].type == type) n++; return n; }
static const rec_t *find(uint16_t cls, uint16_t type) { for (int i = 0; i < g_nev; i++) if (g_ev[i].cls == cls && g_ev[i].type == type) return &g_ev[i]; return NULL; }
static const rec_t *find_d0(uint16_t cls, uint16_t type, uint8_t d0) { for (int i = 0; i < g_nev; i++) if (g_ev[i].cls == cls && g_ev[i].type == type && g_ev[i].d[0] == d0) return &g_ev[i]; return NULL; }
static uint8_t rdp(uint16_t page, uint32_t reg) { uint8_t v = 0xaa; cb_read_reg(&s_fw, page, reg, &v); return v; }
static int wrp(uint16_t page, uint32_t reg, uint8_t v) { return cb_write_reg(&s_fw, page, reg, v); }
static uint8_t rd(uint32_t reg) { return rdp(0, reg); }
static int wr(uint32_t reg, uint8_t v) { return wrp(0, reg, v); }
static uint16_t rd16(uint16_t page, uint32_t reg) { return (uint16_t) ((rdp(page, reg) << 8) | rdp(page, reg + 1)); }
static void wr16(uint16_t page, uint32_t reg, uint16_t v) { wrp(page, reg, (uint8_t) (v >> 8)); wrp(page, reg + 1, (uint8_t) v); }
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static void wrf(uint32_t reg, float f) { uint32_t u = fbits(f); for (int i = 0; i < 4; i++) wrp(1, reg + i, (uint8_t) (u >> (24 - 8 * i))); }
static uint32_t rdf_bits(uint32_t reg) { uint32_t u = 0; for (int i = 0; i < 4; i++) u = (u << 8) | rdp(1, reg + i); return u; }
static uint32_t ev_f(const rec_t *e) { return ((uint32_t) e->d[1] << 24) | ((uint32_t) e->d[2] << 16) | ((uint32_t) e->d[3] << 8) | e->d[4]; }

// Run the core task for ms milliseconds (one turn per millisecond)
static void run(int ms) { for (int i = 0; i < ms; i++) { g_now_us += 1000; core_work(NULL); } }

// Event from another node, nickname 'oaddr', through the core task
static void feed(uint16_t cls, uint8_t type, uint8_t oaddr, int n, const uint8_t *d)
{
  vscp_event_t ev; memset(&ev, 0, sizeof(ev));
  uint8_t buf[64]; if (n) memcpy(buf, d, n);
  ev.vscp_class = cls; ev.vscp_type = type; ev.sizeData = (uint16_t) n; ev.pdata = n ? buf : NULL;
  ev.GUID[15] = oaddr;
  app_feed(&ev);
}

static void dm_row(int row, uint8_t oaddr, uint8_t flags, uint8_t cmask, uint8_t cfilt, uint8_t tmask, uint8_t tfilt, uint8_t action, uint8_t param)
{
  uint8_t r[8] = { oaddr, flags, cmask, cfilt, tmask, tfilt, action, param };
  for (int i = 0; i < 8; i++) wrp(2, 8 * row + i, r[i]);
}
static void dm_clear(void) { for (int r = 0; r < 4; r++) dm_row(r, 0, 0, 0, 0, 0, 0, 0, 0); }

// CLASS1.PROTOCOL event through the vscp-firmware code and the decision matrix
static void protocol(uint8_t type, int n, const uint8_t *d)
{
  vscp_event_t *pev = vscp_fwhlp_newEvent();
  pev->vscp_class = VSCP_CLASS1_PROTOCOL; pev->vscp_type = type;
  pev->sizeData = (uint16_t) n; pev->pdata = malloc(n ? n : 1); if (n) memcpy(pev->pdata, d, n);
  core_work(pev);
  vscp_fwhlp_deleteEvent(&pev);
}

#define IO0 CONFIG_VILNIUS_IO0_GPIO
#define IO1 CONFIG_VILNIUS_IO1_GPIO

int main(void)
{
  uint8_t guid[16] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfe, 1, 2, 3, 4, 5, 6, 0, 0 };
  g_mv[0] = 2500; g_mv[1] = 1000; g_mv[2] = 5000; g_mv[3] = 0;
  CHECK(VILNIUS_TRANSPORT_WIFI == vscp_core_init(), "transport");
  vscp_core_start(guid);
  CHECK(FRMW2_STATE_ACTIVE == s_fw.state, "state %d", s_fw.state);

  printf("* Defaults and register map\n");
  CHECK(0 == rd(0) && 0 == rd(1), "zone/subzone 0");
  {
    static const uint8_t zones[12] = { 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6 };
    for (int r = 0; r < 12; r++) CHECK(zones[r] == rd(2 + r), "zone reg %d = %d", 2 + r, rd(2 + r));
  }
  for (int r = 14; r <= 18; r++) CHECK(0 == rd(r), "control %d", r);
  for (int r = 27; r <= 50; r++) CHECK(0 == rd(r), "interval/alarm %d", r);
  for (int r = 51; r <= 54; r++) CHECK(200 == rd(r), "hysteresis %d", r);
  for (int r = 55; r <= 62; r++) CHECK(0 == rd(r), "measurement interval %d", r);
  CHECK(0 == rd(79) && 0 == rd(80), "I/O control/state");
  CHECK(1 == rd(81), "transport reg (Wi-Fi in this test)");
  CHECK(0 == rd(82) && 0 == rd(127), "page 0 reserved read 0");
  CHECK(VSCP_ERROR_PARAMETER == wr(82, 1) && 0 == rd(82), "reg 82 reserved");
  CHECK(VSCP_ERROR_PARAMETER == wr(81, 2) && 1 == rd(81), "transport range");
  for (int ch = 0; ch < 4; ch++) {
    CHECK(0 == rdp(1, 3 * ch) && 10 == rdp(1, 3 * ch + 1) && 16 == rdp(1, 3 * ch + 2), "measurement event ch %d", ch);
    CHECK(0x3f800000 == rdf_bits(12 + 4 * ch), "k = 1.0, MSB first, ch %d", ch);
    CHECK(0 == rdf_bits(28 + 4 * ch), "m = 0 ch %d", ch);
  }
  CHECK(0x3f == rdp(1, 12) && 0x80 == rdp(1, 13), "k MSB first as in the MDF");
  CHECK(VSCP_ERROR_PARAMETER == wrp(1, 44, 1), "measurement read only");
  CHECK(VSCP_ERROR_PARAMETER == wrp(1, 60, 1) && 0 == rdp(1, 60) && 0 == rdp(1, 127), "page 1 reserved");
  for (int r = 0; r < 32; r++) CHECK(0 == rdp(2, r), "DM empty %d", r);
  CHECK(VSCP_ERROR_SUCCESS == wrp(2, 31, 0x55) && 0x55 == rdp(2, 31), "last DM reg (the PIC could not write page 2)");
  CHECK(VSCP_ERROR_PARAMETER == wrp(2, 32, 1) && 0 == rdp(2, 32), "page 2 reg 32 reserved");
  wrp(2, 31, 0);
  CHECK(VSCP_ERROR_INDEX_OOB == cb_read_reg(&s_fw, 3, 0, (uint8_t[1]){0}), "page 3 OOB");
  CHECK(VSCP_ERROR_INDEX_OOB == wrp(3, 0, 1), "page 3 write OOB");
  CHECK(4 == s_fw.nDmRows && 0x200 == s_fw.regOffsetDm && NULL == s_fw.pDm, "DM info (Level II)");

  printf("* Flat addresses (Level II)\n");
  CHECK(VSCP_ERROR_SUCCESS == wrp(0, 0x205, 0x42) && 0x42 == rdp(2, 5), "0x205 = page 2 reg 5");
  CHECK(0x42 == rdp(0, 0x205), "read 0x205");
  wrp(2, 5, 0);
  CHECK(0x3f == rdp(0, 0x10c), "0x10c = page 1 reg 12");

  printf("* A/D values\n");
  run(20);
  CHECK(512 == rd16(0, 19), "ch0 2.5 V = 512: %d", rd16(0, 19));
  CHECK(205 == rd16(0, 21), "ch1 1.0 V = 205: %d", rd16(0, 21));
  CHECK(1023 == rd16(0, 23), "ch2 5.0 V = 1023: %d", rd16(0, 23));
  CHECK(0 == rd16(0, 25), "ch3 0 V = 0");
  CHECK(VSCP_ERROR_PARAMETER == wr(19, 0) && 512 == rd16(0, 19), "A/D value read only (the PIC wrote EEPROM 0xff)");
  g_mv[2] = 7000; run(20);
  CHECK(1023 == rd16(0, 23), "over 5 V clamps to 1023");
  g_mv[2] = 5000;
  wr(16, 0x08); run(20);
  CHECK(410 == rd16(0, 21), "A input doubles ch1: %d", rd16(0, 21));
  wr(16, 0); run(20);
  CHECK(205 == rd16(0, 21), "back");
  g_mv[3] = -1; run(20);
  CHECK(0 == rd16(0, 25), "no GPIO reads 0");
  g_mv[3] = 0; run(20);

  printf("* Lowest and highest values\n");
  run(1100); // Pending register writes saved
  CHECK(512 == rd16(0, 63) && 512 == rd16(0, 71), "ch0 low/high 512: %d %d", rd16(0, 63), rd16(0, 71));
  CHECK(205 == rd16(0, 65) && 410 == rd16(0, 73), "ch1 low 205, high 410 (doubled): %d %d", rd16(0, 65), rd16(0, 73));
  g_mv[0] = 3000; run(20); g_mv[0] = 2000; run(20); g_mv[0] = 2500; run(20);
  CHECK(409 == rd16(0, 63) && 614 == rd16(0, 71), "ch0 low 409 high 614: %d %d", rd16(0, 63), rd16(0, 71));
  CHECK(s_minmax_pending, "min/max pending");
  {
    int saves = g_nvs_saves;
    run(2000);
    CHECK(saves == g_nvs_saves, "not saved after 2 s");
    run(60000);
    CHECK(saves + 1 == g_nvs_saves && !s_minmax_pending, "saved within a minute (%d)", g_nvs_saves - saves);
  }
  wr16(0, 63, 0xffff); wr16(0, 71, 0); run(20);
  CHECK(512 == rd16(0, 63) && 512 == rd16(0, 71), "written to start over");

  printf("* Periodic A/D value events\n");
  clear(); wr16(0, 27, 100); run(1005);
  {
    int n = count(VSCP_CLASS1_DATA, VSCP_TYPE_DATA_AD);
    const rec_t *e = find(VSCP_CLASS1_DATA, VSCP_TYPE_DATA_AD);
    CHECK(n >= 9 && n <= 11, "about 10 events in 1 s: %d", n);
    CHECK(e && 5 == e->n && 0x60 == e->d[0] && 0 == e->d[1] && 0 == e->d[2] && 0x02 == e->d[3] && 0x00 == e->d[4], "data 0x60 0 0 MSB LSB");
    CHECK(e && 3 == e->prio, "priority 3");
  }
  wr16(0, 27, 0); clear(); run(500);
  CHECK(0 == g_nev, "interval 0 = off");
  clear(); wr16(0, 33, 50); run(120);
  {
    const rec_t *e = find(VSCP_CLASS1_DATA, VSCP_TYPE_DATA_AD);
    CHECK(2 == count(VSCP_CLASS1_DATA, VSCP_TYPE_DATA_AD) && e && 0x63 == e->d[0], "ch3 50 ms, index 3");
  }
  wr16(0, 33, 0);

  printf("* Measurements\n");
  CHECK(fbits(5.0f) == rdf_bits(52), "ch2 1023 -> 5.0 V: %08x", rdf_bits(52));
  CHECK(fabsf(2.5024438f - measurement(0)) < 1e-5f, "ch0 512 -> 2.502 V");
  wrf(12 + 4 * 2, 2.0f); wrf(28 + 4 * 2, 1.0f);
  CHECK(fbits(11.0f) == rdf_bits(52), "k = 2, m = 1 -> 11.0: %08x", rdf_bits(52));
  clear(); wr16(0, 59, 100); run(250);
  {
    const rec_t *e = find(VSCP_CLASS1_MEASUREMENT, VSCP_TYPE_MEASUREMENT_ELECTRICAL_POTENTIAL);
    CHECK(2 == count(10, 16), "two measurement events: %d", count(10, 16));
    CHECK(e && 5 == e->n && 0xa2 == e->d[0] && fbits(11.0f) == ev_f(e), "float coding, ch 2, big endian 11.0");
    CHECK(e && 3 == e->prio, "priority 3");
  }
  // Unit and class bit 8
  wrp(1, 6, 0x08 | 0x40); wrp(1, 7, 0x0a); wrp(1, 8, 6);
  clear(); run(110);
  {
    const rec_t *e = find(256 + 10, 6);
    CHECK(e && 0xaa == e->d[0], "unit 1 in coding byte (0x%02x), class 266", e ? e->d[0] : 0);
  }
  wrp(1, 6, 0); wrp(1, 7, 10); wrp(1, 8, 16); wr16(0, 59, 0);
  wrf(12 + 4 * 2, 1.0f); wrf(28 + 4 * 2, 0.0f);
  // A input: voltage doubled too
  wr(15, 0x08);
  CHECK(fabsf(5.0048876f - measurement(0)) < 1e-5f, "A input doubles the voltage");
  wr(15, 0);

  printf("* Low alarm\n");
  s_fw.alarm_status = 0;
  wr16(0, 37, 300); wr(16, 0x02); // ch1: low set point 300, 1.0 V = 205
  clear(); run(20);
  {
    const rec_t *e = find(VSCP_CLASS1_ALARM, VSCP_TYPE_ALARM_ALARM);
    CHECK(1 == count(1, 2) && e && 0x01 == e->d[0] && 2 == e->d[1] && 2 == e->d[2], "alarm ch 1, ch 1 zone/subzone (PIC used reg 3/4)");
    CHECK(e && 0 == e->prio, "priority 0");
    CHECK(VILNIUS_ALARM_LOW == s_fw.alarm_status, "alarm status bit 1: %02x", s_fw.alarm_status);
  }
  clear(); run(100);
  CHECK(0 == count(1, 2), "sent once");
  g_mv[1] = 2000; run(30); g_mv[1] = 1000; run(30); // 409 < 300 + 200: still in alarm
  CHECK(0 == count(1, 2), "not released under set point + hysteresis");
  g_mv[1] = 2500; run(30); g_mv[1] = 1000; run(30); // 512 > 500: released, then again
  CHECK(1 == count(1, 2), "released over set point + hysteresis, alarm again");
  wr(16, 0); clear(); run(30);
  CHECK(0 == count(1, 2), "disabled");

  printf("* High alarm\n");
  s_fw.alarm_status = 0;
  wr16(0, 49, 800); wr(18, 0x04); g_mv[3] = 5000; // ch3: high set point 800
  clear(); run(20);
  {
    const rec_t *e = find(1, 2);
    CHECK(1 == count(1, 2) && e && 0x83 == e->d[0] && 4 == e->d[1] && 4 == e->d[2], "high alarm index 0x83, zone/subzone 4");
    CHECK(VILNIUS_ALARM_HIGH == s_fw.alarm_status, "alarm status bit 2");
  }
  g_mv[3] = 3500; run(30); g_mv[3] = 5000; run(30); // 716 > 600: not released
  CHECK(1 == count(1, 2), "not released over set point - hysteresis");
  g_mv[3] = 2500; run(30); g_mv[3] = 5000; run(30);
  CHECK(2 == count(1, 2), "released, alarm again");
  wr(18, 0); g_mv[3] = 0; wr16(0, 49, 0); wr16(0, 37, 0); run(30);

  printf("* I/O outputs\n");
  CHECK(GPIO_MODE_INPUT_OUTPUT == g_gpio_mode[IO0] && GPIO_MODE_INPUT_OUTPUT == g_gpio_mode[IO1], "both outputs by default");
  clear();
  CHECK(VSCP_ERROR_SUCCESS == wr(80, 0x03) && 1 == g_level[IO0] && 1 == g_level[IO1] && 0x03 == rd(80), "set both");
  wr(80, 0x02);
  CHECK(0 == g_level[IO0] && 1 == g_level[IO1] && 0x02 == rd(80), "I/O 0 low");
  CHECK(0 == g_nev, "no events for outputs");
  CHECK(0 == s_regs.page0[80], "I/O state not saved");
  wr(80, 0);

  printf("* I/O inputs\n");
  g_level[IO0] = 1;
  clear(); wr(79, 0x11); run(50); // I/O 0 input, events on change
  CHECK(GPIO_MODE_INPUT == g_gpio_mode[IO0] && 0x01 == rd(80), "input reads the pin");
  CHECK(0 == g_nev, "no event for the level when it becomes an input");
  g_level[IO0] = 0; run(50);
  {
    const rec_t *e = find(VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_OFF);
    CHECK(1 == g_nev && e && 0 == e->d[0] && 5 == e->d[1] && 5 == e->d[2], "Off, index 0, zone/subzone 5");
  }
  clear(); g_level[IO0] = 1; run(50);
  CHECK(1 == count(20, 3), "On");
  clear(); g_level[IO0] = 0; run(10); g_level[IO0] = 1; run(50);
  CHECK(0 == g_nev, "a 10 ms glitch is filtered");
  clear(); wr(79, 0x51); g_level[IO0] = 0; run(50);
  CHECK(1 == count(30, 6) && 0 == count(20, 4), "TurnOff with bit 6");
  clear(); wr(79, 0x01); g_level[IO0] = 1; run(50);
  CHECK(0 == g_nev && 0x01 == rd(80), "no event with bit 4 clear, state follows");
  // I/O 1 as input with TurnOn/TurnOff
  g_level[IO1] = 0;
  clear(); wr(79, 0x01 | 0x02 | 0x20 | 0x80); g_level[IO1] = 1; run(50);
  {
    const rec_t *e = find(30, 5);
    CHECK(e && 1 == e->d[0] && 6 == e->d[1] && 6 == e->d[2], "I/O 1 TurnOn, index 1, zone/subzone 6");
  }
  // Latch while input, driven when it becomes an output
  wr(80, 0x00); g_level[IO0] = 1;
  CHECK(1 == g_level[IO0], "input pin not driven");
  wr(79, 0x02);
  CHECK(GPIO_MODE_INPUT_OUTPUT == g_gpio_mode[IO0] && 0 == g_level[IO0], "output again, driven low from the latch");
  wr(79, 0); wr(80, 0); g_level[IO1] = 0; run(30);

  printf("* Decision matrix: SET/CLR/TOGGLE\n");
  // As in the manual example: CLASS1.CONTROL TurnOn -> SET I/O 0
  dm_row(0, 0x00, 0x80, 0xff, 0x1e, 0xff, 0x05, VILNIUS_ACTION_SET, 0x01);
  clear(); feed(30, 5, 0x22, 3, (uint8_t[]){ 0, 0, 0 });
  CHECK(1 == g_level[IO0] && 0 == g_level[IO1] && 0x01 == rd(80), "TurnOn sets I/O 0");
  CHECK(0 == g_nev, "no events for SET");
  feed(30, 6, 0x22, 0, NULL);
  CHECK(1 == g_level[IO0], "other type: no match");
  feed(VSCP_CLASS1_PROTOCOL, 5, 0x22, 0, NULL);
  dm_row(0, 0x00, 0x80, 0xff, 0x1e, 0xff, 0x05, VILNIUS_ACTION_CLR, 0x01);
  feed(VSCP_CLASS1_PROTOCOL, 5, 0x22, 0, NULL);
  CHECK(1 == g_level[IO0], "protocol class ignored");
  feed(30, 5, 0x22, 0, NULL);
  CHECK(0 == g_level[IO0], "CLR I/O 0");
  dm_row(0, 0x00, 0x80, 0xff, 0x1e, 0xff, 0x05, VILNIUS_ACTION_SET, 0x03);
  feed(30, 5, 0x22, 0, NULL);
  CHECK(0x03 == rd(80), "SET param 3: both");
  dm_row(0, 0x00, 0x80, 0xff, 0x1e, 0xff, 0x05, VILNIUS_ACTION_TOGGLE, 0x02);
  feed(30, 5, 0x22, 0, NULL);
  CHECK(0x01 == rd(80), "TOGGLE I/O 1");
  feed(30, 5, 0x22, 0, NULL);
  CHECK(0x03 == rd(80), "TOGGLE again");
  dm_row(0, 0x00, 0x80, 0xff, 0x1e, 0xff, 0x05, VILNIUS_ACTION_CLR, 0xfc);
  feed(30, 5, 0x22, 0, NULL);
  CHECK(0x03 == rd(80), "bits 2-7 of the parameter do nothing");
  dm_row(0, 0x00, 0x80, 0xff, 0x1e, 0xff, 0x05, 9, 0x03);
  feed(30, 5, 0x22, 0, NULL);
  CHECK(0x03 == rd(80), "unknown action");
  wr(80, 0);
  // SET on an input: only the latch
  wr(79, 0x01); g_level[IO0] = 0;
  dm_row(0, 0x00, 0x80, 0xff, 0x1e, 0xff, 0x05, VILNIUS_ACTION_SET, 0x01);
  feed(30, 5, 0x22, 0, NULL);
  CHECK(0 == g_level[IO0] && 0x00 == rd(80) && 0x01 == s_io_latch, "SET on an input: latch only");
  wr(79, 0);
  CHECK(1 == g_level[IO0], "driven high when it becomes an output");
  wr(80, 0);

  printf("* Decision matrix: zone, subzone, origin, class bit 8, rows\n");
  wr(0, 5); wr(1, 6);
  dm_row(0, 0, 0x80 | 0x10, 0xff, 30, 0xff, 5, VILNIUS_ACTION_SET, 1);
  feed(30, 5, 1, 3, (uint8_t[]){ 0, 4, 6 });
  CHECK(0 == rd(80), "wrong zone");
  feed(30, 5, 1, 1, (uint8_t[]){ 0 });
  CHECK(0 == rd(80), "zone check without zone byte");
  feed(30, 5, 1, 3, (uint8_t[]){ 0, 5, 9 });
  CHECK(1 == rd(80), "right zone");
  wr(80, 0);
  feed(30, 5, 1, 2, (uint8_t[]){ 0, 255 });
  CHECK(1 == rd(80), "zone 255");
  wr(80, 0);
  dm_row(0, 0, 0x80 | 0x08, 0xff, 30, 0xff, 5, VILNIUS_ACTION_SET, 1);
  feed(30, 5, 1, 3, (uint8_t[]){ 0, 0, 5 });
  CHECK(0 == rd(80), "subzone = module zone does not match");
  feed(30, 5, 1, 3, (uint8_t[]){ 0, 0, 6 });
  CHECK(1 == rd(80), "module subzone matches");
  wr(80, 0); wr(0, 0); wr(1, 0);
  // Origin: byte 0 of the row (the PIC read the flags from byte 0)
  dm_row(0, 0x33, 0x80 | 0x40, 0xff, 30, 0xff, 5, VILNIUS_ACTION_SET, 1);
  feed(30, 5, 0x22, 0, NULL);
  CHECK(0 == rd(80), "wrong origin");
  feed(30, 5, 0x33, 0, NULL);
  CHECK(1 == rd(80), "right origin");
  wr(80, 0);
  dm_row(0, 0, 0x80 | 0x02 | 0x01, 0xff, 0x00, 0, 0, VILNIUS_ACTION_SET, 1);
  feed(256, 3, 1, 0, NULL);
  CHECK(1 == rd(80), "class 256 with filter bit 8");
  wr(80, 0);
  feed(20, 3, 1, 0, NULL);
  CHECK(0 == rd(80), "class 20 does not match filter 256");
  dm_row(0, 0, 0x00, 0, 0, 0, 0, VILNIUS_ACTION_SET, 3);
  dm_row(3, 0, 0x80, 0xff, 30, 0xff, 5, VILNIUS_ACTION_SET, 2);
  feed(30, 5, 1, 0, NULL);
  CHECK(0x02 == rd(80), "row 4 (last) runs, disabled row 1 does not");
  wr(80, 0);
  dm_row(1, 0, 0x80, 0xff, 30, 0xff, 5, VILNIUS_ACTION_SET, 1);
  feed(30, 5, 1, 0, NULL);
  CHECK(0x03 == rd(80), "two rows on one event");
  wr(80, 0);
  // CLASS2.LEVEL1: 16 byte GUID, then the Level I data
  {
    uint8_t l2[19] = { 0 };
    feed(512 + 30, 5, 1, 19, l2);
    CHECK(0x03 == rd(80), "CLASS2.LEVEL1 TurnOn");
    wr(80, 0);
    feed(1040, 5, 1, 0, NULL);
    CHECK(0 == rd(80), "Level II class ignored");
  }
  dm_clear();

  printf("* Sync and STATUS\n");
  clear(); feed(VSCP_CLASS1_CONTROL, VSCP_TYPE_CONTROL_SYNC, 1, 3, (uint8_t[]){ 0x0f, 255, 255 });
  CHECK(4 == g_nev && 4 == count(15, 2), "type 0: four A/D values (%d)", g_nev);
  CHECK(find_d0(15, 2, 0x62) && 0x03 == find_d0(15, 2, 0x62)->d[3], "ch2 1023");
  clear(); feed(30, 26, 1, 3, (uint8_t[]){ 0x16, 255, 255 });
  CHECK(2 == g_nev && find_d0(10, 16, 0xa1) && find_d0(10, 16, 0xa2), "type 1: measurements ch1 and ch2 (PIC only did 0xF_)");
  clear(); feed(30, 26, 1, 3, (uint8_t[]){ 0x20, 255, 255 });
  {
    const rec_t *e = find(15, 1);
    CHECK(1 == g_nev && e && 3 == e->n && 0x60 == e->d[0] && 0 == e->d[2], "type 2: I/O, integer coding (PIC sent 0x30)");
  }
  wr(80, 0x02); clear(); feed(30, 26, 1, 3, (uint8_t[]){ 0xff, 255, 255 });
  CHECK(9 == g_nev && find(15, 1) && 0x02 == find(15, 1)->d[2], "0xff: 4 + 4 + I/O (%d)", g_nev);
  wr(80, 0);
  wr(0, 7);
  clear(); feed(30, 26, 1, 3, (uint8_t[]){ 0xff, 6, 255 });
  CHECK(0 == g_nev, "other zone");
  feed(30, 26, 1, 3, (uint8_t[]){ 0xff, 7, 255 });
  CHECK(9 == g_nev, "module zone");
  clear(); feed(30, 26, 1, 2, (uint8_t[]){ 0xff, 7 });
  CHECK(0 == g_nev, "short Sync ignored");
  // STATUS / STATUSALL: always the module zone
  dm_row(0, 0, 0x80, 0xff, 30, 0xff, 5, VILNIUS_ACTION_STATUS, 0x11);
  clear(); feed(30, 5, 1, 0, NULL);
  CHECK(1 == g_nev && find_d0(10, 16, 0xa0), "STATUS 0x11: measurement ch0");
  dm_row(0, 0, 0x80, 0xff, 30, 0xff, 5, VILNIUS_ACTION_STATUSALL, 0);
  clear(); feed(30, 5, 1, 0, NULL);
  CHECK(9 == g_nev, "STATUSALL: everything (%d)", g_nev);
  wr(0, 0); dm_clear();

  printf("* CLASS1.PROTOCOL register access\n");
  clear();
  protocol(VSCP_TYPE_PROTOCOL_WRITE_REGISTER, 3, (uint8_t[]){ 0x10, 80, 0x01 });
  CHECK(1 == g_level[IO0] && 1 == count(0, 10), "I/O 0 on via protocol write, RW response");
  wr(80, 0);
  clear();
  protocol(VSCP_TYPE_PROTOCOL_READ_REGISTER, 2, (uint8_t[]){ 0x10, 23 });
  {
    const rec_t *rw = find(0, 10);
    CHECK(rw && 23 == rw->d[0] && 0x03 == rw->d[1], "read A/D ch2 MSB");
  }
  // Decision matrix over Level II: extended page write/read, page 2
  protocol(VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_WRITE, 8, (uint8_t[]){ 0x10, 0, 2, 0, 0x00, 0x80, 0xff, 0x1e });
  protocol(VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_WRITE, 8, (uint8_t[]){ 0x10, 0, 2, 4, 0xff, 0x05, 0x01, 0x01 });
  CHECK(0x80 == rdp(2, 1) && 0x1e == rdp(2, 3) && 0x01 == rdp(2, 7), "row 1 written");
  clear();
  protocol(VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_READ, 5, (uint8_t[]){ 0x10, 0, 2, 0, 2 });
  {
    const rec_t *rw = find(0, VSCP_TYPE_PROTOCOL_EXTENDED_PAGE_RESPONSE);
    CHECK(rw && 6 == rw->n && 2 == rw->d[2] && 0 == rw->d[4] && 0x80 == rw->d[5], "extended page read page 2");
  }
  feed(30, 5, 0, 0, NULL);
  CHECK(1 == g_level[IO0], "manual example: TurnOn sets I/O 0");
  wr(80, 0); dm_clear();
  clear();
  protocol(VSCP_TYPE_PROTOCOL_GET_MATRIX_INFO, 1, (uint8_t[]){ 0x10 });
  {
    const rec_t *rw = find(0, VSCP_TYPE_PROTOCOL_GET_MATRIX_INFO_RESPONSE);
    CHECK(rw && 22 == rw->n && 8 == rw->d[16] && 4 == rw->d[17] && 0x02 == rw->d[20] && 0 == rw->d[21], "matrix info Level II: row size 8, 4 rows at 0x200");
  }

  printf("* Restart restores the registers and the I/O directions\n");
  wr(79, 0x13); wr16(0, 27, 1234); wrf(12, 3.5f); dm_row(2, 1, 0x80, 2, 3, 4, 5, 1, 2);
  regs_save();
  memset(&s_regs, 0, sizeof(s_regs));
  vscp_core_init(); vscp_core_start(guid);
  CHECK(0x13 == rd(79) && GPIO_MODE_INPUT == g_gpio_mode[IO0] && GPIO_MODE_INPUT == g_gpio_mode[IO1], "I/O directions applied at start");
  CHECK(1234 == rd16(0, 27) && fbits(3.5f) == rdf_bits(12) && 0x80 == rdp(2, 17), "saved registers");
  wr(79, 0); wr16(0, 27, 0); wrf(12, 1.0f); dm_clear();

  printf("* Restore defaults\n");
  wr(0, 3); wr(2, 99); wr(79, 0x01); wr(80, 0x02); wrp(1, 1, 22); wrp(2, 9, 0x80); wr16(0, 35, 77);
  cb_restore_defaults(&s_fw);
  CHECK(0 == rd(0) && 1 == rd(2) && 0 == rd(79) && 0 == rd(80) && 10 == rdp(1, 1) && 0 == rdp(2, 9) && 0 == rd16(0, 35) && 1 == rd(81),
        "defaults");
  CHECK(GPIO_MODE_INPUT_OUTPUT == g_gpio_mode[IO0] && 0 == g_level[IO1], "I/O outputs, low");

  printf("* Level I (CAN): page select, matrix info\n");
  s_regs.page0[REG0_TRANSPORT] = VILNIUS_TRANSPORT_CAN;
  s_regs.nickname              = 0x20;
  regs_save();
  CHECK(VILNIUS_TRANSPORT_CAN == vscp_core_init(), "CAN transport");
  vscp_core_start(guid);
  for (int i = 0; i < 10 && FRMW2_STATE_ACTIVE != s_fw.state; i++) vscp_frmw2_work(&s_fw, NULL);
  CHECK(FRMW2_STATE_ACTIVE == s_fw.state && 0x20 == s_fw.nickname && VSCP_LEVEL1 == s_fw.level, "Level I active, state %d", s_fw.state);
  CHECK(0 == s_fw.regOffsetDm && 2 == s_fw.pageDm, "DM offset 0, page 2");
  wrp(2, 0, 0x77);
  protocol(VSCP_TYPE_PROTOCOL_WRITE_REGISTER, 3, (uint8_t[]){ 0x20, 0x93, 2 });
  CHECK(2 == s_fw.page_select, "page select %d", s_fw.page_select);
  clear();
  protocol(VSCP_TYPE_PROTOCOL_READ_REGISTER, 2, (uint8_t[]){ 0x20, 0 });
  {
    const rec_t *rw = find(0, 10);
    CHECK(rw && 2 == rw->n && 0 == rw->d[0] && 0x77 == rw->d[1], "page 2 reg 0 via read register");
  }
  protocol(VSCP_TYPE_PROTOCOL_WRITE_REGISTER, 3, (uint8_t[]){ 0x20, 1, 0x80 });
  CHECK(0x80 == rdp(2, 1), "write page 2 reg 1 (the PIC checked page 3)");
  protocol(VSCP_TYPE_PROTOCOL_WRITE_REGISTER, 3, (uint8_t[]){ 0x20, 0x93, 1 });
  clear();
  protocol(VSCP_TYPE_PROTOCOL_READ_REGISTER, 2, (uint8_t[]){ 0x20, 13 });
  {
    const rec_t *rw = find(0, 10);
    CHECK(rw && 0x80 == rw->d[1], "page 1 reg 13 (k LSB side)");
  }
  protocol(VSCP_TYPE_PROTOCOL_WRITE_REGISTER, 3, (uint8_t[]){ 0x20, 0x93, 0 });
  protocol(VSCP_TYPE_PROTOCOL_WRITE_REGISTER, 3, (uint8_t[]){ 0x20, 80, 0x02 });
  CHECK(1 == g_level[IO1], "page 0 again: I/O state");
  clear();
  protocol(VSCP_TYPE_PROTOCOL_GET_MATRIX_INFO, 1, (uint8_t[]){ 0x20 });
  {
    const rec_t *rw = find(0, VSCP_TYPE_PROTOCOL_GET_MATRIX_INFO_RESPONSE);
    CHECK(rw && 4 == rw->n && 4 == rw->d[0] && 0 == rw->d[1] && 0 == rw->d[2] && 2 == rw->d[3], "matrix info Level I: 4 rows, offset 0, page 2");
  }
  // Alarm status (standard register 0x80) is read and cleared
  s_fw.alarm_status = VILNIUS_ALARM_HIGH | VILNIUS_ALARM_LOW;
  clear();
  protocol(VSCP_TYPE_PROTOCOL_READ_REGISTER, 2, (uint8_t[]){ 0x20, 0x80 });
  {
    const rec_t *rw = find(0, 10);
    CHECK(rw && 0x80 == rw->d[0] && 0x06 == rw->d[1] && 0 == s_fw.alarm_status, "alarm status read and cleared");
  }
  // Events on CAN: an A/D report
  clear(); wr16(0, 27, 100); run(150);
  CHECK(1 == count(15, 2), "A/D report on CAN");

  printf("\n%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
