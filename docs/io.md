# I/O channels

The Vilnius has two digital I/O channels, 0 and 1. Each one can be an **input** or an **output**, set in the I/O control register (page 0, register 79). See [Hardware](./hardware.md) for the GPIOs and levels.

## I/O control register (79)

| Bit | Description |
| --- | ----------- |
| 0 | Direction of I/O channel 0. 0 = output, 1 = input. |
| 1 | Direction of I/O channel 1. 0 = output, 1 = input. |
| 2-3 | Reserved. |
| 4 | Send an event when input I/O 0 changes. |
| 5 | Send an event when input I/O 1 changes. |
| 6 | I/O 0: send CLASS1.CONTROL, TurnOn/TurnOff instead of CLASS1.INFORMATION, On/Off. |
| 7 | I/O 1: send CLASS1.CONTROL, TurnOn/TurnOff instead of CLASS1.INFORMATION, On/Off. |

The register is saved, and the directions are set from it when the module starts. Default 0: both channels are outputs, low.

## Outputs

An output is set in two ways:

- **I/O state register** (page 0, register 80): bit 0 sets I/O 0, bit 1 sets I/O 1 (1 = high). The value is not saved: the outputs are low after a restart.
- **Decision matrix**: the actions SET, CLR and TOGGLE, with the channels in the parameter (bit 0 = I/O 0, bit 1 = I/O 1). See [Decision matrix](./decisionmatrix.md).

Setting an output sends no event. A value set for a channel that is an input is kept, and is driven when the channel becomes an output, as the port latch of the PIC on the CAN4VSCP Vilnius.

## Inputs

Reading the I/O state register gives the level of an input in its bit (1 = high). An output reads the value it is set to.

When bit 4 (I/O 0) or 5 (I/O 1) of the I/O control register is set, the module sends an event when the input changes:

| Input | Bit 6/7 clear | Bit 6/7 set |
| ----- | ------------- | ----------- |
| Goes high | [CLASS1.INFORMATION, On (20, 3)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type3) | [CLASS1.CONTROL, TurnOn (30, 5)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type5) |
| Goes low | [CLASS1.INFORMATION, Off (20, 4)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type4) | [CLASS1.CONTROL, TurnOff (30, 6)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type6) |

The event has the channel (0 or 1) in byte 0 and the zone and subzone of the channel (page 0, registers 10-13) in bytes 1 and 2. With TurnOn/TurnOff the module can switch other nodes directly, for example a relay module that has TurnOn/TurnOff in its decision matrix.

The inputs are read every 10 ms and must be stable for two reads in a row, so pulses shorter than 20-30 ms are not seen. An input that is already high when the channel is made an input sends no event; the first event comes on the first change.

## I/O state in status reports

CLASS1.CONTROL, Sync with sensor index 0x20 (or 0xFF), and the decision matrix STATUS/STATUSALL actions, send [CLASS1.DATA, I/O value (15, 1)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.data?id=type1) with data `0x60, 0, state`: integer coding, and the I/O state register in the last byte. See [A/D channels](./adchannels.md#status-reports-sync).

[filename](./bottom-copyright.md ':include')
