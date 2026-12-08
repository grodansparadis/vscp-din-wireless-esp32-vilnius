# A/D channels

The Vilnius has four A/D channels, 0-3, for 0-5 V. They are read every 10 ms. See [Hardware](./hardware.md) for the input circuit and the GPIO of each channel.

## The A/D value

Each reading is scaled to a **10-bit value, 0-1023 for 0-5 V**, as on the CAN4VSCP Vilnius, so set points and values from a CAN4VSCP Vilnius setup can be used as they are.

    A/D value = input voltage × 1023 / 5.0

| Input | A/D value |
| ----- | --------- |
| 0 V | 0 |
| 1.0 V | 205 |
| 2.5 V | 512 |
| 5.0 V or more | 1023 |

When bit 3 of the channel control register is set (the **A input**, 0-10 V on the CAN4VSCP Vilnius) the reading is **doubled** (0-2046) before it is used anywhere: in the value registers, the events, the alarms, the lowest/highest values and the measurement.

The value of each channel can be read in page 0, registers 19-26 (MSB first). They are read only.

## Periodic A/D value events

Write a report interval in **milliseconds** (1-65535, about one minute at most) to page 0, registers 27-34, and the module sends [CLASS1.DATA, A/D value (15, 2)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.data?id=type2) for the channel with that interval. 0 (default) turns it off. The first event is sent one interval after the register is written.

Do not set a too short interval: four channels at 10 ms on a CAN4VSCP bus are 400 events a second.

## Measurements

The module can also report a channel as a **measurement**, a 32-bit floating point value in any unit, calculated as

    measurement = k × voltage + m

where *voltage* is the voltage at the input, A/D value × 5.0 / 1023 (doubled with the A input), and k and m are 32-bit floats in page 1. With the defaults (k = 1, m = 0, CLASS1.MEASUREMENT, Electrical potential) the measurement is the input voltage in volts.

| What | Page 1 registers | Default |
| ---- | ---------------- | ------- |
| Event setting (unit, class bit 8) | 0, 3, 6, 9 for channel 0-3 | 0 |
| Event class, low eight bits | 1, 4, 7, 10 | 10, [CLASS1.MEASUREMENT](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement) |
| Event type | 2, 5, 8, 11 | 16, [Electrical potential (voltage)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement?id=type16) |
| k, float, MSB first | 12-15, 16-19, 20-23, 24-27 | 1.0 (0x3F800000) |
| m, float, MSB first | 28-31, 32-35, 36-39, 40-43 | 0.0 |
| The measurement now, float, MSB first (read only) | 44-47, 48-51, 52-55, 56-59 | |

Write a report interval in milliseconds to page 0, registers 55-62, and the module sends the measurement event for the channel with that interval (0 = off).

The event carries the value as a float: byte 0 is the data coding `0b101uuiii` (float, unit *uu* from bits 3-4 of the event setting register, channel *iii*), bytes 1-4 the value, MSB first. See [Events](./events.md).

### Examples

| Sensor | Event | Unit (setting bits 3-4) | k | m |
| ------ | ----- | ----------------------- | - | - |
| A voltage, in volts | 10, 16 (Electrical potential) | 0 (volt) | 1.0 | 0.0 |
| 0-5 V temperature transmitter for -40 to +60 °C | 10, 6 (Temperature) | 1 (°C, setting 0x08) | 20.0 | -40.0 |
| 4-20 mA over 250 Ω (1-5 V) for 0-10 bar | 10, 12 (Pressure) | 0 (pascal) | 250000.0 | -250000.0 |
| 0-10 V humidity on the A input, 0-100 % | 10, 35 (Relative humidity) | 0 (%) | 10.0 | 0.0 |

The [remote variables](./remotevar.md) `chN_k` and `chN_m` in the MDF let VSCP Works write k and m as numbers. To calibrate a channel, measure two known voltages, and solve k and m from the two readings.

## Alarms

Each channel has a low and a high alarm, turned on with bits 1 and 2 of the channel control register (page 0, registers 15-18).

- **Low alarm**: when the A/D value goes **below** the low alarm set point (registers 35-42), the module sends [CLASS1.ALARM, Alarm occurred (1, 2)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.alarm?id=type2) with the channel (0-3) in byte 0, and sets bit 1 of the alarm status register. It is sent again only after the value has gone back **above the set point + the hysteresis** (registers 51-54, default 200).
- **High alarm**: when the A/D value goes **above** the high alarm set point (registers 43-50), the alarm is sent with the channel + 128 (0x80-0x83) in byte 0, and bit 2 of the alarm status is set. It is sent again after the value has gone back **below the set point - the hysteresis**.

Byte 1 and 2 of the alarm are the zone and subzone of the channel (page 0, registers 2-9). The set points are A/D values (0-1023, or 0-2046 with the A input). See [Alarms](./alarms.md).

## Lowest and highest values

The module keeps the lowest and the highest A/D value read on each channel, in page 0, registers 63-70 and 71-78. They are saved within a minute of a change, so they survive a restart. Write 0xFFFF to a lowest value or 0 to a highest value to start it over. After a restore of the defaults they start over.

## Status reports (Sync)

[CLASS1.CONTROL, Sync (30, 26)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type26) and the STATUS/STATUSALL decision matrix actions ask the module for its values. Byte 0 of the Sync is the *sensor index*:

| Bits 7-4 | Reports |
| -------- | ------- |
| 0 | A/D value events for the channels set in bits 0-3 |
| 1 | Measurement events for the channels set in bits 0-3 |
| 2 | The I/O state (CLASS1.DATA, I/O value). Bits 0-3 not used |
| 15 | All three for the channels set in bits 0-3 (0xFF = everything) |

Bytes 1 and 2 are the zone and subzone; they must be the module zone and subzone (page 0, registers 0 and 1) or 255. A Sync with fewer than three data bytes is ignored.

[filename](./bottom-copyright.md ':include')
