# Remote variables

Remote variables (abstractions in the [MDF](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius/tree/main/mdf)) are the 16-bit and floating point values of the module, read and written as numbers in VSCP Works instead of as separate registers. They use the same names as on the CAN4VSCP Vilnius.

16-bit values are unsigned, MSB first. Floats are 32-bit IEEE 754, MSB first.

| Name | Type | Page | Registers | Access | Description |
| ---- | ---- | ---- | --------- | ------ | ----------- |
| ch0_value | uint16 | 0 | 19, 20 | r | A/D value channel 0 |
| ch1_value | uint16 | 0 | 21, 22 | r | A/D value channel 1 |
| ch2_value | uint16 | 0 | 23, 24 | r | A/D value channel 2 |
| ch3_value | uint16 | 0 | 25, 26 | r | A/D value channel 3 |
| ch0_report_interval | uint16 | 0 | 27, 28 | rw | A/D report interval channel 0 (ms) |
| ch1_report_interval | uint16 | 0 | 29, 30 | rw | A/D report interval channel 1 (ms) |
| ch2_report_interval | uint16 | 0 | 31, 32 | rw | A/D report interval channel 2 (ms) |
| ch3_report_interval | uint16 | 0 | 33, 34 | rw | A/D report interval channel 3 (ms) |
| ch0_low_alarm | uint16 | 0 | 35, 36 | rw | Low alarm set point channel 0 |
| ch1_low_alarm | uint16 | 0 | 37, 38 | rw | Low alarm set point channel 1 |
| ch2_low_alarm | uint16 | 0 | 39, 40 | rw | Low alarm set point channel 2 |
| ch3_low_alarm | uint16 | 0 | 41, 42 | rw | Low alarm set point channel 3 |
| ch0_high_alarm | uint16 | 0 | 43, 44 | rw | High alarm set point channel 0 |
| ch1_high_alarm | uint16 | 0 | 45, 46 | rw | High alarm set point channel 1 |
| ch2_high_alarm | uint16 | 0 | 47, 48 | rw | High alarm set point channel 2 |
| ch3_high_alarm | uint16 | 0 | 49, 50 | rw | High alarm set point channel 3 |
| ch0_measurement_report_interval | uint16 | 0 | 55, 56 | rw | Measurement report interval channel 0 (ms) |
| ch1_measurement_report_interval | uint16 | 0 | 57, 58 | rw | Measurement report interval channel 1 (ms) |
| ch2_measurement_report_interval | uint16 | 0 | 59, 60 | rw | Measurement report interval channel 2 (ms) |
| ch3_measurement_report_interval | uint16 | 0 | 61, 62 | rw | Measurement report interval channel 3 (ms) |
| ch0_low | uint16 | 0 | 63, 64 | rw | Lowest A/D value channel 0 |
| ch1_low | uint16 | 0 | 65, 66 | rw | Lowest A/D value channel 1 |
| ch2_low | uint16 | 0 | 67, 68 | rw | Lowest A/D value channel 2 |
| ch3_low | uint16 | 0 | 69, 70 | rw | Lowest A/D value channel 3 |
| ch0_high | uint16 | 0 | 71, 72 | rw | Highest A/D value channel 0 |
| ch1_high | uint16 | 0 | 73, 74 | rw | Highest A/D value channel 1 |
| ch2_high | uint16 | 0 | 75, 76 | rw | Highest A/D value channel 2 |
| ch3_high | uint16 | 0 | 77, 78 | rw | Highest A/D value channel 3 |
| ch0_k | float | 1 | 12-15 | rw | Linearization k channel 0 (default 1.0) |
| ch1_k | float | 1 | 16-19 | rw | Linearization k channel 1 (default 1.0) |
| ch2_k | float | 1 | 20-23 | rw | Linearization k channel 2 (default 1.0) |
| ch3_k | float | 1 | 24-27 | rw | Linearization k channel 3 (default 1.0) |
| ch0_m | float | 1 | 28-31 | rw | Linearization m channel 0 (default 0.0) |
| ch1_m | float | 1 | 32-35 | rw | Linearization m channel 1 (default 0.0) |
| ch2_m | float | 1 | 36-39 | rw | Linearization m channel 2 (default 0.0) |
| ch3_m | float | 1 | 40-43 | rw | Linearization m channel 3 (default 0.0) |
| ch0_measurement_value | float | 1 | 44-47 | r | Measurement channel 0 |
| ch1_measurement_value | float | 1 | 48-51 | r | Measurement channel 1 |
| ch2_measurement_value | float | 1 | 52-55 | r | Measurement channel 2 |
| ch3_measurement_value | float | 1 | 56-59 | r | Measurement channel 3 |

The CAN4VSCP Vilnius MDF named the measurement report interval of channel 0 `ch0_report_interval`, the same name as the A/D report interval. Here it is `ch0_measurement_report_interval`, as for the other channels.

> A 16-bit value is written as two register writes. The module saves the registers one second after the last write, so the two bytes are always saved together, but for a moment between the writes the value is half old, half new. Set an interval to 0 first if that matters.

[filename](./bottom-copyright.md ':include')
