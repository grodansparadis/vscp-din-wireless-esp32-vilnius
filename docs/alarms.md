# Alarms

Each A/D channel has a low and a high alarm, turned on with bits 1 and 2 of its control register (page 0, registers 15-18). When an alarm occurs the module sends [CLASS1.ALARM, Alarm occurred (1, 2)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.alarm?id=type2) and sets a bit in the alarm status standard register (0x80):

| Bit | Description |
| --- | ----------- |
| 0 | Reserved. |
| 1 | A low alarm has occurred. |
| 2 | A high alarm has occurred. |
| 3-7 | Reserved. |

The alarm status bits are cleared when the register is read. On Wi-Fi the alarm status register is at the Level II address 0xFFFFFF80.

## When an alarm is sent

- **Low alarm**: the A/D value goes below the low alarm set point (page 0, registers 35-42). The alarm event has the channel (0-3) in byte 0.
- **High alarm**: the A/D value goes above the high alarm set point (page 0, registers 43-50). The alarm event has the channel + 128 (0x80-0x83) in byte 0.

Bytes 1 and 2 of the alarm event are the zone and subzone of the channel (page 0, registers 2-9).

An alarm is sent once. It can be sent again when the value has gone back past the set point by the hysteresis (page 0, registers 51-54, default 200): above *low set point + hysteresis* for a low alarm, below *high set point - hysteresis* for a high alarm. Turning the alarm off in the control register also releases it.

### Example

Channel 0 measures a tank level, 0-5 V for empty to full. You want an alarm when it goes under 10 % and over 90 %:

| Page | Register | Value | |
| ---- | -------- | ----- | - |
| 0 | 35, 36 | 0x00, 0x66 (102) | Low alarm set point: 10 % of 1023 |
| 0 | 43, 44 | 0x03, 0x99 (921) | High alarm set point: 90 % of 1023 |
| 0 | 51 | 20 | Hysteresis: 2 % |
| 0 | 15 | 0x06 | Low and high alarm on |

The low alarm is sent when the level goes under 102 and can be sent again when it has been over 122; the high alarm when it goes over 921, again after it has been under 901.

[filename](./bottom-copyright.md ':include')
