# Registers

All VSCP modules have a set of 8-bit registers. Registers 128-255 are the standard registers; their content is the same for all VSCP modules (GUID, MDF URL, nickname, alarm status, page select, ...). See the [VSCP specification](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_register_abstraction_model).

The lower 128 registers are for the module. The Vilnius has **three pages**: page 0 for the zones and the A/D and I/O settings and values, page 1 for the measurement events and linearization, and page 2 for the decision matrix. Select the page with the page select standard registers (0x92 MSB, 0x93 LSB) or use the extended page read/write events, which carry the page. The register map is the same as on the [CAN4VSCP Vilnius](https://github.com/grodansparadis/can4vscp-vilnius); register 81 on page 0 is new.

16-bit values are two registers, **MSB first**. Floating point values are four registers, a 32-bit IEEE 754 float, **MSB first**. VSCP Works shows them as numbers through the [remote variables](./remotevar.md) of the MDF.

Registers marked *saved* are kept in flash and used after a restart. On Wi-Fi (Level II) the registers also have a flat address, page × 256 + register; see [Transports](./transports.md).

## Overview

| Page | Register | Description | Access | Saved |
| ---- | -------- | ----------- | ------ | ----- |
| 0 | 0-1 | Module zone, subzone | rw | yes |
| 0 | 2-9 | Zone, subzone for A/D channel 0-3 | rw | yes |
| 0 | 10-13 | Zone, subzone for I/O channel 0-1 | rw | yes |
| 0 | 14 | Module control (reserved) | rw | yes |
| 0 | 15-18 | A/D channel control 0-3 | rw | yes |
| 0 | 19-26 | A/D value 0-3 | r | |
| 0 | 27-34 | A/D report interval 0-3 (ms) | rw | yes |
| 0 | 35-42 | Low alarm set point 0-3 | rw | yes |
| 0 | 43-50 | High alarm set point 0-3 | rw | yes |
| 0 | 51-54 | Alarm hysteresis 0-3 | rw | yes |
| 0 | 55-62 | Measurement report interval 0-3 (ms) | rw | yes |
| 0 | 63-70 | Lowest A/D value 0-3 | rw | yes |
| 0 | 71-78 | Highest A/D value 0-3 | rw | yes |
| 0 | 79 | I/O control | rw | yes |
| 0 | 80 | I/O state | rw | |
| 0 | 81 | Transport (ESP32) | rw | yes |
| 0 | 82-127 | Reserved, read 0 | r | |
| 1 | 0-11 | Measurement event setting, class, type for channel 0-3 | rw | yes |
| 1 | 12-27 | Linearization k for channel 0-3 (float) | rw | yes |
| 1 | 28-43 | Linearization m for channel 0-3 (float) | rw | yes |
| 1 | 44-59 | Measurement for channel 0-3 (float) | r | |
| 1 | 60-127 | Reserved, read 0 | r | |
| 2 | 0-31 | Decision matrix, 4 rows | rw | yes |
| 2 | 32-127 | Reserved, read 0 | r | |

Writing a read only or reserved register gives an error (the Read/Write response has the value read back instead of the one written).

## Page 0

### Zones (0-13)

| Register | Description | Default |
| -------- | ----------- | ------- |
| 0 | Zone of the module. Checked by decision matrix rows with the zone flag, and by Sync. | 0 |
| 1 | Subzone of the module. Checked by decision matrix rows with the subzone flag, and by Sync. | 0 |
| 2 | Zone for A/D channel 0 | 1 |
| 3 | Subzone for A/D channel 0 | 1 |
| 4 | Zone for A/D channel 1 | 2 |
| 5 | Subzone for A/D channel 1 | 2 |
| 6 | Zone for A/D channel 2 | 3 |
| 7 | Subzone for A/D channel 2 | 3 |
| 8 | Zone for A/D channel 3 | 4 |
| 9 | Subzone for A/D channel 3 | 4 |
| 10 | Zone for I/O channel 0 | 5 |
| 11 | Subzone for I/O channel 0 | 5 |
| 12 | Zone for I/O channel 1 | 6 |
| 13 | Subzone for I/O channel 1 | 6 |

The zone and subzone of an A/D channel are sent in its alarm events, those of an I/O channel in its On/Off events.

### Module control (14)

Reserved. It can be written and is saved, but is not used.

### A/D channel control (15-18)

One register for each channel, 15 for channel 0 ... 18 for channel 3. Default 0.

| Bit | Description |
| --- | ----------- |
| 0 | Reserved. |
| 1 | Enable the low alarm. |
| 2 | Enable the high alarm. |
| 3 | The A input is used: the real voltage is double what is read. The A/D value is multiplied by two before it is used in the registers, events, alarms and calculations. |
| 4-7 | Reserved. |

### A/D values (19-26)

| Register | Description |
| -------- | ----------- |
| 19, 20 | A/D value channel 0 (MSB, LSB) |
| 21, 22 | A/D value channel 1 (MSB, LSB) |
| 23, 24 | A/D value channel 2 (MSB, LSB) |
| 25, 26 | A/D value channel 3 (MSB, LSB) |

0-1023 for 0-5 V; 0-2046 with the A input. Read only. See [A/D channels](./adchannels.md).

### A/D report interval (27-34)

| Register | Description |
| -------- | ----------- |
| 27, 28 | Channel 0 (MSB, LSB) |
| 29, 30 | Channel 1 (MSB, LSB) |
| 31, 32 | Channel 2 (MSB, LSB) |
| 33, 34 | Channel 3 (MSB, LSB) |

The interval in **milliseconds** (1-65535) between CLASS1.DATA, A/D value events for the channel. 0 (default) = off. Do not set it so low that the bus is flooded.

### Alarm set points (35-50)

| Register | Description |
| -------- | ----------- |
| 35, 36 | Low alarm set point channel 0 (MSB, LSB) |
| 37, 38 | Low alarm set point channel 1 (MSB, LSB) |
| 39, 40 | Low alarm set point channel 2 (MSB, LSB) |
| 41, 42 | Low alarm set point channel 3 (MSB, LSB) |
| 43, 44 | High alarm set point channel 0 (MSB, LSB) |
| 45, 46 | High alarm set point channel 1 (MSB, LSB) |
| 47, 48 | High alarm set point channel 2 (MSB, LSB) |
| 49, 50 | High alarm set point channel 3 (MSB, LSB) |

A/D values. Default 0. The alarms are turned on in the channel control registers. See [Alarms](./alarms.md).

### Alarm hysteresis (51-54)

| Register | Description | Default |
| -------- | ----------- | ------- |
| 51 | Hysteresis channel 0 | 200 |
| 52 | Hysteresis channel 1 | 200 |
| 53 | Hysteresis channel 2 | 200 |
| 54 | Hysteresis channel 3 | 200 |

An 8-bit value (0-255, in A/D steps). A low alarm is released when the A/D value goes over the low set point + the hysteresis, a high alarm when it goes under the high set point - the hysteresis. Only then can the alarm be sent again.

### Measurement report interval (55-62)

| Register | Description |
| -------- | ----------- |
| 55, 56 | Channel 0 (MSB, LSB) |
| 57, 58 | Channel 1 (MSB, LSB) |
| 59, 60 | Channel 2 (MSB, LSB) |
| 61, 62 | Channel 3 (MSB, LSB) |

The interval in **milliseconds** (1-65535) between measurement events for the channel. 0 (default) = off. The event is set on page 1.

### Lowest and highest values (63-78)

| Register | Description | Default |
| -------- | ----------- | ------- |
| 63, 64 | Lowest A/D value channel 0 (MSB, LSB) | 0xFFFF |
| 65, 66 | Lowest A/D value channel 1 (MSB, LSB) | 0xFFFF |
| 67, 68 | Lowest A/D value channel 2 (MSB, LSB) | 0xFFFF |
| 69, 70 | Lowest A/D value channel 3 (MSB, LSB) | 0xFFFF |
| 71, 72 | Highest A/D value channel 0 (MSB, LSB) | 0 |
| 73, 74 | Highest A/D value channel 1 (MSB, LSB) | 0 |
| 75, 76 | Highest A/D value channel 2 (MSB, LSB) | 0 |
| 77, 78 | Highest A/D value channel 3 (MSB, LSB) | 0 |

The lowest and highest A/D value read since they were last written. Saved within a minute of a change. Write 0xFFFF (lowest) or 0 (highest) to start over. A channel without a GPIO does not change them.

### I/O control (79)

| Bit | Description |
| --- | ----------- |
| 0 | Direction of I/O channel 0. 0 = output, 1 = input. |
| 1 | Direction of I/O channel 1. 0 = output, 1 = input. |
| 2-3 | Reserved. |
| 4 | Send [CLASS1.INFORMATION, On](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type3)/[Off](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type4) when input I/O 0 changes. |
| 5 | Send On/Off when input I/O 1 changes. |
| 6 | Send [CLASS1.CONTROL, TurnOn](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type5)/[TurnOff](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type6) instead of On/Off for I/O 0. |
| 7 | Send TurnOn/TurnOff instead of On/Off for I/O 1. |

Default 0. See [I/O channels](./io.md).

### I/O state (80)

| Bit | Description |
| --- | ----------- |
| 0 | I/O channel 0. Read: the level of an input, or the value of an output. Write: set the output (1 = high). |
| 1 | I/O channel 1, as bit 0. |
| 2-7 | Reserved, read 0. |

Not saved; the outputs are low after a restart. Writing sends no event.

### Transport (81)

| Value | Transport |
| ----- | --------- |
| 0 | CAN (CAN4VSCP, Level I) |
| 1 | Wi-Fi (Level II: link protocol, UDP, multicast, MQTT) |

Used after the next restart. Other values are refused. The default is set in menuconfig (*Transport on first start*, CAN). Register 81 was not used on the CAN4VSCP Vilnius. See [Transports](./transports.md).

## Page 1

### Measurement events (0-11)

Three registers for each channel: 0-2 for channel 0, 3-5 for channel 1, 6-8 for channel 2, 9-11 for channel 3.

| Register | Description | Default |
| -------- | ----------- | ------- |
| 0, 3, 6, 9 | Event setting, see below | 0 |
| 1, 4, 7, 10 | Event class, low eight bits | 10, [CLASS1.MEASUREMENT](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement) |
| 2, 5, 8, 11 | Event type | 16, [Electrical potential (voltage)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement?id=type16) |

Event setting bits:

| Bit | Description |
| --- | ----------- |
| 0-2 | Reserved. |
| 3-4 | Unit, put in bits 3-4 of the data coding byte. The units of each type are in the [specification](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement). |
| 5 | Reserved. |
| 6 | Bit 8 of the event class (class 256-511). |
| 7 | Reserved. |

### Linearization k and m (12-43)

| Register | Description | Default |
| -------- | ----------- | ------- |
| 12-15 | k channel 0 (float, MSB first) | 1.0 (0x3F, 0x80, 0, 0) |
| 16-19 | k channel 1 | 1.0 |
| 20-23 | k channel 2 | 1.0 |
| 24-27 | k channel 3 | 1.0 |
| 28-31 | m channel 0 (float, MSB first) | 0.0 |
| 32-35 | m channel 1 | 0.0 |
| 36-39 | m channel 2 | 0.0 |
| 40-43 | m channel 3 | 0.0 |

measurement = k × voltage + m, where voltage = A/D value × 5.0 / 1023. See [A/D channels](./adchannels.md#measurements).

### Measurements (44-59)

| Register | Description |
| -------- | ----------- |
| 44-47 | Measurement channel 0 (float, MSB first) |
| 48-51 | Measurement channel 1 |
| 52-55 | Measurement channel 2 |
| 56-59 | Measurement channel 3 |

Calculated when the register is read. Read only.

## Page 2

### Decision matrix (0-31)

Four rows of eight bytes: row 1 at 0-7, row 2 at 8-15, row 3 at 16-23, row 4 at 24-31. See [Decision matrix](./decisionmatrix.md).

## Standard registers

| Register | Value on this module |
| -------- | -------------------- |
| 0x80 Alarm status | Bit 1: low alarm, bit 2: high alarm. Cleared when read. See [Alarms](./alarms.md). |
| 0x81, 0x82 Firmware code version | 2.0 (the version of the vscp-firmware Level II code) |
| 0x92, 0x93 Page select | 0, 1 or 2 |
| 0x94-0x96 Firmware version | 1.1.0 |
| 0x97 Bootloader algorithm | 0xFF, no VSCP bootloader |
| 0x98 Buffer size, 0x99 Pages used | 0 (deprecated registers) |
| 0xD0-0xFF GUID, MDF URL | GUID from the Wi-Fi MAC address. MDF URL `eurosource.se/vilnius_esp32.xml` |

[filename](./bottom-copyright.md ':include')
