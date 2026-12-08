# Events

## Events sent by the module

| Event | When | Priority |
| ----- | ---- | -------- |
| [CLASS1.DATA (15), Type=2, A/D value](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.data?id=type2) | Each A/D report interval, and on a status request. | 3 |
| [CLASS1.MEASUREMENT (10)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement), type set on page 1 (default 16, Electrical potential) | Each measurement report interval, and on a status request. | 3 |
| [CLASS1.ALARM (1), Type=2, Alarm occurred](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.alarm?id=type2) | A low or high alarm. | 0 |
| [CLASS1.INFORMATION (20), Type=3, On](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type3) | An I/O input with events on went high (I/O control bit 6/7 clear). | 3 |
| [CLASS1.INFORMATION (20), Type=4, Off](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type4) | An I/O input with events on went low. | 3 |
| [CLASS1.CONTROL (30), Type=5, TurnOn](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type5) | An I/O input with events on went high (I/O control bit 6/7 set). | 3 |
| [CLASS1.CONTROL (30), Type=6, TurnOff](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type6) | An I/O input with events on went low (I/O control bit 6/7 set). | 3 |
| [CLASS1.DATA (15), Type=1, I/O value](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.data?id=type1) | On a status request for the I/O state. | 3 |

### A/D value

| Byte | Content |
| ---- | ------- |
| 0 | Data coding `0b01100iii`: integer, default unit, channel *iii* (0x60-0x63) |
| 1 | 0 |
| 2 | 0 |
| 3 | A/D value, MSB |
| 4 | A/D value, LSB |

### Measurement

| Byte | Content |
| ---- | ------- |
| 0 | Data coding `0b101uuiii`: 32-bit float, unit *uu* (bits 3-4 of the event setting register), channel *iii* (0-3) |
| 1-4 | The measurement, 32-bit float, MSB first |

The class is the class register for the channel (page 1), plus 256 when bit 6 of the event setting is set; the type is the type register.

### Alarm occurred

| Byte | Content |
| ---- | ------- |
| 0 | Channel 0-3 for a low alarm, 0x80-0x83 (bit 7 set) for a high alarm |
| 1 | Zone of the channel (page 0, registers 2, 4, 6, 8) |
| 2 | Subzone of the channel (page 0, registers 3, 5, 7, 9) |

### On, Off, TurnOn, TurnOff

| Byte | Content |
| ---- | ------- |
| 0 | I/O channel, 0 or 1 |
| 1 | Zone of the I/O channel (page 0, register 10 or 12) |
| 2 | Subzone of the I/O channel (page 0, register 11 or 13) |

### I/O value

| Byte | Content |
| ---- | ------- |
| 0 | Data coding 0x60: integer, default unit, index 0 |
| 1 | 0 |
| 2 | The I/O state register (bit 0 = I/O 0, bit 1 = I/O 1) |

On Wi-Fi the events have the GUID of the module and, with SNTP, the time. On CAN they are CAN4VSCP frames from the nickname of the module, and are not sent before the module has a nickname.

The module also sends the standard VSCP protocol events: replies to register reads and writes, the new node online event at nickname discovery, and a heartbeat every minute ([Transports](./transports.md)).

## Events the module acts on

- **CLASS1.PROTOCOL** (0): register read/write, page read/write, extended page read/write, *who is there*, decision matrix info, set/drop nickname, GUID reset sequence, reset device. On Wi-Fi also **CLASS2.PROTOCOL** (1024) register read/write.
- **[CLASS1.CONTROL, Sync (30, 26)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type26)**: status report. Byte 0 the sensor index, bytes 1 and 2 the zone and subzone (the module zone and subzone, or 255). See [A/D channels](./adchannels.md#status-reports-sync).
- **Any other event** that matches a row of the [decision matrix](./decisionmatrix.md), for example [CLASS1.CONTROL, TurnOn (30, 5)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type5) and TurnOff (30, 6).

[filename](./bottom-copyright.md ':include')
