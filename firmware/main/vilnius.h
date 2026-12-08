/*
  vilnius.h - VSCP Vilnius A/D module for the ESP32

  Four A/D channels (0-5 V, read as 10-bit values 0-1023 as on the
  CAN4VSCP Vilnius) and two digital I/O channels that can be inputs or
  outputs. For each A/D channel the module can

    - report the A/D value periodically (CLASS1.DATA, A/D value)
    - report a measurement periodically, k * voltage + m as a 32-bit float
      in a configurable CLASS1.MEASUREMENT event
    - send low and high alarms (CLASS1.ALARM) with hysteresis
    - keep the lowest and highest value ever read

  The I/O channels send On/Off (or TurnOn/TurnOff) when an input changes, and
  are set by register writes and by the decision matrix (SET, CLR, TOGGLE).
  The decision matrix can also ask for a status report (STATUS, STATUSALL),
  as CLASS1.CONTROL, Sync does.

  Register map, events and decision matrix are the same as on the CAN4VSCP
  Vilnius (https://github.com/grodansparadis/can4vscp-vilnius), so the same
  tools and setups work.

  The node talks VSCP over one of two transports, selected in register 81
  (page 0), with the init button or in menuconfig:

    CAN   - Level I node on a CAN4VSCP bus (125 kbit/s, nickname discovery)
    Wi-Fi - Level II node: VSCP link protocol, UDP, multicast and MQTT

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2015-2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#ifndef _VILNIUS_H_
#define _VILNIUS_H_

#include <stdint.h>

#include <vscp.h>
#include <vscp-firmware-helper.h>

#define VILNIUS_AD_CHANNELS 4
#define VILNIUS_IO_CHANNELS 2

// A/D values are 10-bit, 0-1023 for 0-5 V at the input, as on the CAN4VSCP
// Vilnius. The measurement voltage is A/D value * 5.0 / 1023.
#define VILNIUS_AD_MAX        1023
#define VILNIUS_AD_FULL_SCALE 5.0f // Volt at VILNIUS_AD_MAX

// ---------------------------------------------------------------------------
//                           Registers, page 0
// ---------------------------------------------------------------------------
// Same as on the CAN4VSCP Vilnius. [P] = saved in flash. 16-bit values are
// MSB first.

#define REG0_ZONE             0  // Module zone [P]
#define REG0_SUBZONE          1  // Module subzone [P]
#define REG0_CH0_ZONE         2  // Zone/subzone for A/D channel 0-3, 2-9 [P]
#define REG0_CH0_SUBZONE      3
#define REG0_IO0_ZONE         10 // Zone/subzone for I/O channel 0-1, 10-13 [P]
#define REG0_IO0_SUBZONE      11
#define REG0_CONTROL_MODULE   14 // Module control, reserved [P]
#define REG0_CONTROL_CH0      15 // A/D channel control 0-3, 15-18 [P]
#define REG0_AD_VALUE_CH0     19 // A/D value 0-3, 19-26, read only
#define REG0_AD_REPORT_CH0    27 // A/D report interval (ms) 0-3, 27-34 [P]
#define REG0_ALARM_LOW_CH0    35 // Low alarm set point 0-3, 35-42 [P]
#define REG0_ALARM_HIGH_CH0   43 // High alarm set point 0-3, 43-50 [P]
#define REG0_HYSTERESIS_CH0   51 // Alarm hysteresis 0-3 (8-bit), 51-54 [P]
#define REG0_MEAS_REPORT_CH0  55 // Measurement report interval (ms) 0-3, 55-62 [P]
#define REG0_ABS_LOW_CH0      63 // Lowest A/D value read 0-3, 63-70 [P]
#define REG0_ABS_HIGH_CH0     71 // Highest A/D value read 0-3, 71-78 [P]
#define REG0_CONTROL_IO       79 // I/O control [P]
#define REG0_IO_STATE         80 // I/O state, not saved
#define REG0_PAGE0_END        81 // First register after the CAN4VSCP Vilnius map
// ESP32 extension (register 81 is not used on the CAN4VSCP Vilnius)
#define REG0_TRANSPORT        81 // 0 = CAN, 1 = Wi-Fi. Used after a restart [P]
#define REG0_COUNT            82 // 82-127 reserved, read 0

// A/D channel control register (15-18) bits
#define CTRL_AD_LOW_ALARM  0x02 // Enable the low alarm
#define CTRL_AD_HIGH_ALARM 0x04 // Enable the high alarm
#define CTRL_AD_A_INPUT    0x08 // The "A" input is used: the reading is doubled

// I/O control register (79) bits
#define CTRL_IO0_INPUT     0x01 // I/O 0 is an input (0 = output)
#define CTRL_IO1_INPUT     0x02 // I/O 1 is an input (0 = output)
#define CTRL_IO0_EVENT     0x10 // Send an event when input I/O 0 changes
#define CTRL_IO1_EVENT     0x20 // Send an event when input I/O 1 changes
#define CTRL_IO0_TURNONOFF 0x40 // I/O 0: TurnOn/TurnOff instead of On/Off
#define CTRL_IO1_TURNONOFF 0x80 // I/O 1: TurnOn/TurnOff instead of On/Off

// ---------------------------------------------------------------------------
//                           Registers, page 1
// ---------------------------------------------------------------------------
// Linearization of the A/D channels: measurement = k * voltage + m, sent as
// a 32-bit float (MSB first) in a configurable measurement event.

#define REG1_MEAS_SETTING_CH0 0  // Event setting channel 0 (3 registers per channel, 0-11) [P]
#define REG1_MEAS_CLASS_CH0   1  // Event class, low eight bits [P]
#define REG1_MEAS_TYPE_CH0    2  // Event type [P]
#define REG1_K_CH0            12 // k, float, MSB first, channel 0-3, 12-27 [P]
#define REG1_M_CH0            28 // m, float, MSB first, channel 0-3, 28-43 [P]
#define REG1_MEAS_VALUE_CH0   44 // Measurement, float, MSB first, channel 0-3, 44-59, read only
#define REG1_SAVED_COUNT      44 // 0-43 are saved
#define REG1_COUNT            60 // 60-127 reserved, read 0

// Measurement event setting register (page 1: 0, 3, 6, 9) bits
#define MEAS_SETTING_UNIT_MASK  0x18 // Bits 3-4: unit, put in the data coding byte
#define MEAS_SETTING_CLASS_BIT8 0x40 // Bit 6: bit 8 of the event class

// ---------------------------------------------------------------------------
//                           Registers, page 2
// ---------------------------------------------------------------------------

#define VILNIUS_DM_PAGE     2 // Decision matrix page
#define REG2_DM             0 // Decision matrix (page 2, 0-31) [P]
#define VILNIUS_DM_ROWS     4
#define VILNIUS_DM_ROW_SIZE 8 // Level I rows: oaddr, flags, class mask, class filter,
                              // type mask, type filter, action, action parameter
#define REG2_DM_COUNT       (VILNIUS_DM_ROWS * VILNIUS_DM_ROW_SIZE) // 32-127 reserved, read 0

// Level II nodes can also use a flat register address: page * 256 + register,
// so the decision matrix is at 0x200-0x21F.
#define VILNIUS_DM_FLAT_ADDR (VILNIUS_DM_PAGE * 256 + REG2_DM)

// Transports (register 81)
#define VILNIUS_TRANSPORT_CAN  0
#define VILNIUS_TRANSPORT_WIFI 1

// Decision matrix actions
#define VILNIUS_ACTION_NOOP      0 // No operation
#define VILNIUS_ACTION_SET       1 // Set outputs high (parameter: bit 0 = I/O 0, bit 1 = I/O 1)
#define VILNIUS_ACTION_CLR       2 // Set outputs low (parameter as SET)
#define VILNIUS_ACTION_TOGGLE    3 // Toggle outputs (parameter as SET)
#define VILNIUS_ACTION_STATUS    4 // Status report (parameter: sensor index as in CLASS1.CONTROL, Sync)
#define VILNIUS_ACTION_STATUSALL 5 // Status report for all channels

// Sensor index of CLASS1.CONTROL, Sync and the STATUS action: the high
// nibble selects what to report, the low nibble the channels (bit 0 =
// channel 0 ...). 0xF0-0xFF reports everything for the channels set.
#define SYNC_TYPE_AD          0x0 // A/D values
#define SYNC_TYPE_MEASUREMENT 0x1 // Measurements
#define SYNC_TYPE_IO          0x2 // I/O state (channel bits not used)
#define SYNC_TYPE_ALL         0xF // All of them

// Alarm status bits (standard register 0x80), as in the manual
#define VILNIUS_ALARM_LOW  0x02
#define VILNIUS_ALARM_HIGH 0x04

// High alarm: bit 7 of the alarm event index
#define VILNIUS_ALARM_INDEX_HIGH 0x80

// Init button
#define VILNIUS_BUTTON_NICKNAME_MS  2500  // Hold this long: new nickname (CAN)
#define VILNIUS_BUTTON_TRANSPORT_MS 10000 // Hold this long: change transport and restart

// Registers are saved this long after the last change
#define VILNIUS_SAVE_DELAY_MS 1000u
// The lowest/highest values change with the readings: saved less often
#define VILNIUS_SAVE_MINMAX_MS 60000u

// A/D channels are read this often, I/O inputs polled this often
#define VILNIUS_SAMPLE_MS 10u

// ---------------------------------------------------------------------------
//                                VSCP core
// ---------------------------------------------------------------------------

/*!
  Load the saved registers. Must be called first.
  @return The transport to use (VILNIUS_TRANSPORT_CAN or VILNIUS_TRANSPORT_WIFI)
*/
int
vscp_core_init(void);

/*!
  Start the VSCP node: set up the A/D channels, I/O, LED and button and start
  the task that runs the VSCP firmware. All VSCP work (protocol, decision
  matrix, register access, A/D and I/O) is done in that task; the transports
  give it the events they receive with vscp_core_post().

  @param guid GUID of the node
*/
void
vscp_core_start(const uint8_t *guid);

/*!
  Give an event received by a transport to the node.

  @param pev Event (allocated with vscp_fwhlp_newEvent). On success the node
             owns it and deletes it; on an error the caller still owns it.
  @return VSCP_ERROR_SUCCESS or VSCP_ERROR_FIFO_FULL
*/
int
vscp_core_post(vscp_event_t *pev);

/*!
  @return The GUID of the node (16 bytes)
*/
const uint8_t *
vscp_core_guid(void);

/*!
  Set the IPv4 address of the node (Wi-Fi). Zero when there is no address.

  @param addr IPv4 address in network byte order (esp_ip4_addr_t.addr)
*/
void
vscp_core_set_ip(uint32_t addr);

/*!
  Save pending register changes and restart the node (from the core task).
*/
void
vscp_core_request_restart(void);

/*!
  @return The time as a VSCP timestamp: nanoseconds since 1970 when the time
          is set (SNTP), else nanoseconds since the start.
*/
uint64_t
vscp_core_timestamp_ns(void);

// ---------------------------------------------------------------------------
//                               A/D inputs
// ---------------------------------------------------------------------------

/*!
  Set up the ADC for the four A/D channels (adc_input.c).
  @return 0 on success
*/
int
adc_input_init(void);

/*!
  Read an A/D channel.
  @param ch Channel 0-3
  @return The voltage at the module input in millivolts (the voltage at the
          ESP32 pin times the input divider), or -1 when the channel has no
          GPIO or could not be read.
*/
int
adc_input_read_mv(int ch);

// ---------------------------------------------------------------------------
//                     Transports (events from the node)
// ---------------------------------------------------------------------------

// Wi-Fi. Each one copies the event if it wants it; the caller keeps ownership.
void
link_server_send_event(const vscp_event_t *pev);
void
udp_transport_send_event(const vscp_event_t *pev);
void
mqtt_transport_send_event(const vscp_event_t *pev);

void
link_server_start(void);
void
udp_transport_start(void);
void
mqtt_transport_start(void);

// CAN (CAN4VSCP, Level I)

/*!
  Start the TWAI (CAN) controller at 125 kbit/s and the receive task.
  Received VSCP frames are given to the node with vscp_core_post().
  @return 0 on success
*/
int
can_transport_start(void);

/*!
  Send a Level I event as a CAN4VSCP frame.
  @param pev Event (class < 512, at most 8 data bytes). The nickname is taken
             from GUID[15].
  @return VSCP_ERROR_SUCCESS, VSCP_ERROR_PARAMETER for an event that can not
          be sent on CAN or VSCP_ERROR_TIMEOUT when the send queue is full.
*/
int
can_transport_send_event(const vscp_event_t *pev);

#endif // _VILNIUS_H_
