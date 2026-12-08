# Decision matrix

The decision matrix lets other nodes' events set the I/O outputs and ask for status reports. The full description of the decision matrix is [in the specification](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_decision_matrix).

The Vilnius has a Level I decision matrix with **four rows** on **register page 2**, registers 0-31 (row 1 at 0-7, row 2 at 8-15, row 3 at 16-23, row 4 at 24-31). On Wi-Fi it is also at the Level II addresses 0x200-0x21F. Each row is eight bytes:

| Byte | Name | Description |
| ---- | ---- | ----------- |
| 0 | Oaddr | Originating address: the nickname of the node that may trigger the row, if bit 6 of the flags is set. On Wi-Fi the last byte of the sender GUID. |
| 1 | Flags | See below. |
| 2 | Class mask | Low eight bits of the class mask. Bit 8 is bit 1 of the flags. |
| 3 | Class filter | Low eight bits of the class filter. Bit 8 is bit 0 of the flags. |
| 4 | Type mask | |
| 5 | Type filter | |
| 6 | Action | What to do, see the table below. |
| 7 | Action parameter | The I/O channels, or the sensor index, see below. |

## Flags

| Bit | Description |
| --- | ----------- |
| 7 | Enable the row. Clear it while you edit a row. |
| 6 | Check the originating address. |
| 5 | Hardcoded. Not used. |
| 4 | Check the zone: byte 1 of the event must be the module zone (register 0) or 255. |
| 3 | Check the subzone: byte 2 of the event must be the module subzone (register 1) or 255. |
| 2 | Reserved. |
| 1 | Bit 8 of the class mask. |
| 0 | Bit 8 of the class filter. |

An event with fewer data bytes than the zone or subzone check needs does not match.

## Masks and filters

An event matches a row when, for each bit where the mask is one, the event has the same value as the filter:

| Mask bit | Filter bit | Event bit | Result |
| -------- | ---------- | --------- | ------ |
| 0 | x | x | Accept |
| 1 | 0 | 0 | Accept |
| 1 | 0 | 1 | Reject |
| 1 | 1 | 0 | Reject |
| 1 | 1 | 1 | Accept |

- To match one class, set all class mask bits to one (255, and bit 1 of the flags) and put the class in the filter.
- To match all classes, set the class mask to 0. The same goes for the type.

## Actions

| Code | Action | Parameter | Description |
| ---- | ------ | --------- | ----------- |
| 0 | **NOOP** | Not used | No operation. Will do absolutely nothing. |
| 1 | **SET** | I/O channels | Set the outputs of the I/O channels high. |
| 2 | **CLR** | I/O channels | Set the outputs of the I/O channels low. |
| 3 | **TOGGLE** | I/O channels | Toggle the outputs of the I/O channels. |
| 4 | **STATUS** | Sensor index | Report status, as when the module gets a [CLASS1.CONTROL, Sync](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type26), with the zone and subzone of the module. |
| 5 | **STATUSALL** | Not used | As STATUS with sensor index 0xFF: all A/D values, all measurements and the I/O state. |

Other action codes do nothing.

### I/O channels (SET, CLR, TOGGLE)

The parameter is a bit mask: **bit 0 = I/O channel 0, bit 1 = I/O channel 1**. So 1 is I/O 0, 2 is I/O 1 and 3 both. The other bits are not used.

SET, CLR and TOGGLE send no events. For a channel that is an input they change the value it gets when it becomes an output, not the pin. See [I/O channels](./io.md).

### Sensor index (STATUS)

| Bits 7-4 | Reports |
| -------- | ------- |
| 0 | CLASS1.DATA, A/D value for the channels in bits 0-3 |
| 1 | The measurement event for the channels in bits 0-3 |
| 2 | CLASS1.DATA, I/O value |
| 15 | All of them for the channels in bits 0-3 |

For example 0x13 reports the measurements of channel 0 and 1, and 0x20 the I/O state. See [A/D channels](./adchannels.md#status-reports-sync).

Protocol events (CLASS1.PROTOCOL) never trigger a row. All rows are checked for each event, so several rows can act on the same event.

## Example

You want to set I/O 0 high when a [CLASS1.CONTROL, TurnOn (30, 5)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type5) is received. Populate row 1 (page 2, registers 0-7) with:

| Byte | Value | Description |
| ---- | ----- | ----------- |
| 0 | **0x00** | Oaddr, not used. |
| 1 | **0x80** | Flags: enable the row. Set bit 4 (0x90) to also check the zone. |
| 2 | **0xff** | Class mask: just one class. |
| 3 | **0x1e** | Class filter: CLASS1.CONTROL (30). |
| 4 | **0xff** | Type mask: just one type. |
| 5 | **0x05** | Type filter: TurnOn. |
| 6 | **0x01** | Action: SET. |
| 7 | **0x01** | Parameter: I/O 0 (bit 0). |

Add a second row with type filter 0x06 (TurnOff) and action 0x02 (CLR) to set it low again.

### Report everything every minute

Every VSCP node sends a heartbeat each minute. A row for [CLASS1.INFORMATION, Node heartbeat (20, 9)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type9) from one node (flags 0xC0: enabled and check the originating address, its nickname in byte 0) with action 0x05 STATUSALL makes the module report all its values each time that node sends its heartbeat:

| Oaddr | Flags | Class mask/filter | Type mask/filter | Action | Parameter |
| ----- | ----- | ----------------- | ---------------- | ------ | --------- |
| nickname | 0xC0 | 0xFF / 20 | 0xFF / 9 | 0x05 STATUSALL | 0 |

[filename](./bottom-copyright.md ':include')
