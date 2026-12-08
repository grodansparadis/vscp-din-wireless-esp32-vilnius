# Recipes

## A temperature every minute

A 0-5 V temperature transmitter for -40 to +60 °C on channel 0. Report it as CLASS1.MEASUREMENT, Temperature in °C each minute:

| Page | Register | Value | |
| ---- | -------- | ----- | - |
| 1 | 0, 1, 2 | 0x08, 10, 6 | Event setting: unit 1 (°C). CLASS1.MEASUREMENT, Temperature |
| 1 | 12-15 | 0x41, 0xA0, 0x00, 0x00 | k = 20.0 (100 °C over 5 V) |
| 1 | 28-31 | 0xC2, 0x20, 0x00, 0x00 | m = -40.0 |
| 0 | 55, 56 | 0xEA, 0x60 | Measurement report interval: 60000 ms |

With VSCP Works write `ch0_k` and `ch0_m` as numbers instead of the bytes. 2.5 V in gives 10.0 °C.

## A tank alarm that switches a pump

Channel 1 measures the level in a tank, 0-5 V for empty to full. A pump on I/O 0 fills the tank. The module sends an alarm under 20 % and over 95 %, and the alarms run the pump through the decision matrix, so it works without any other node:

| Page | Register | Value | |
| ---- | -------- | ----- | - |
| 0 | 37, 38 | 0x00, 0xCD (205) | Low alarm set point channel 1, 20 % |
| 0 | 45, 46 | 0x03, 0xCC (972) | High alarm set point channel 1, 95 % |
| 0 | 52 | 10 | Hysteresis 1 % |
| 0 | 16 | 0x06 | Low and high alarm on, channel 1 |

The module does not see its own events in the decision matrix. Let another node, or a VSCP daemon script, turn the alarms into TurnOn/TurnOff to the module; or put the rows on a relay module next to it:

| Page | Register | Value | |
| ---- | -------- | ----- | - |
| 2 | 0-7 | 0, 0x80, 0xFF, 30, 0xFF, 5, 0x01, 0x01 | Row 1: TurnOn → SET I/O 0 |
| 2 | 8-15 | 0, 0x80, 0xFF, 30, 0xFF, 6, 0x02, 0x01 | Row 2: TurnOff → CLR I/O 0 |

## A door contact

A door contact to ground on I/O 1, with the pull-up turned on in menuconfig (or an external pull-up to 3.3 V). Open door = high:

| Page | Register | Value | |
| ---- | -------- | ----- | - |
| 0 | 79 | 0x22 | I/O 1 input, send On/Off when it changes |
| 0 | 12, 13 | 2, 14 | Zone 2, subzone 14 for I/O 1 |

The module sends CLASS1.INFORMATION, On (20, 3) when the door opens and Off (20, 4) when it closes, with index 1, zone 2, subzone 14. Set 0xA2 instead to send CLASS1.CONTROL, TurnOn/TurnOff, which can switch a light on a relay module directly.

## Status of everything when a controller starts

A controller that has just started wants the values of all modules. It sends CLASS1.CONTROL, Sync (30, 26) with `0xFF, 255, 255`, and the module answers with four A/D values, four measurements and the I/O state.

[filename](./bottom-copyright.md ':include')
