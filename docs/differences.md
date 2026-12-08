# Differences from the CAN4VSCP Vilnius

The ESP32 module has the same register map (pages 0, 1 and 2), events and decision matrix (four Level I rows on page 2, actions NOOP, SET, CLR, TOGGLE, STATUS and STATUSALL) as the [CAN4VSCP Vilnius](https://github.com/grodansparadis/can4vscp-vilnius) (firmware 1.0.4, MDF `vilnius_1.xml`). On a CAN4VSCP bus it works as the CAN4VSCP Vilnius. These are the differences.

## New

| | |
| - | - |
| Wi-Fi | VSCP Level II over the link protocol, UDP, multicast and MQTT, as an alternative to CAN. See [Transports](./transports.md). |
| Register 81 (page 0) | Transport (0 = CAN, 1 = Wi-Fi). Register 81 was not used on the CAN4VSCP Vilnius. |
| Init button held 10 s | Changes the transport and restarts. |
| GPIO per channel | Each A/D and I/O channel can be put on any GPIO, or on none (-1), in menuconfig. |
| MDF | `vilnius_esp32.xml` in the [mdf](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius/tree/main/mdf) folder, with the new register, the decision matrix registers by name, the alarm bits, the events, and the errors below corrected. |

## Not the same

| CAN4VSCP Vilnius | ESP32 |
| ---------------- | ----- |
| 10-bit PIC ADC with a 5 V reference. | The 12-bit ESP32 ADC1 with calibration, through a divider, scaled to the same 0-1023 for 0-5 V. It is less exact, in particular close to 0 V and full scale; use k and m to calibrate. See [Hardware](./hardware.md). |
| 5 V I/O. | 3.3 V I/O, without pull-up unless turned on in menuconfig. |
| A/D channels read in the main loop. | Read every 10 ms. Reports and alarms use the latest reading. |
| Inputs read without filtering. | Inputs must be stable for two reads 10 ms apart. |
| VSCP bootloader. | No VSCP bootloader (algorithm 0xFF); the firmware is updated over USB/serial. |

## Fixed

These are things the CAN4VSCP Vilnius firmware 1.0.4, its manual or its MDF did not do as documented. The ESP32 firmware does it the documented way.

| CAN4VSCP Vilnius 1.0.4 | ESP32 |
| ---------------------- | ----- |
| The decision matrix flags were read from the originating address byte (byte 0) of the row, so the enable, zone and class bit 8 flags did not work as set. | Byte 0 is the originating address and byte 1 the flags, as in the specification and the manual. |
| Writes to page 2 checked for page 3, so the decision matrix could not be written with register writes. | Page 2 registers 0-31 can be written. |
| On page 1 the EEPROM locations of the channel 3 event setting and class overlapped. | Each register has its own place. |
| The A/D value registers (19-26) could be written, and the write went to EEPROM address 0xFF. | They are read only. |
| The alarm event took its zone and subzone from the wrong registers. | Bytes 1 and 2 are the zone and subzone of the channel (registers 2-9). |
| The alarm status bits were 0x01 (low) and 0x10 (high). | Bit 1 (0x02) for low and bit 2 (0x04) for high, as in the manual. |
| The A input bit (bit 3 of the channel control) was documented but did nothing. | The reading is doubled. |
| The measurement float was sent little endian. | Big endian (MSB first), as the specification and the manual say. |
| Class bit 8 of the measurement event added 512 to the class. | It adds 256 (class 256-511). |
| The I/O value event had data coding 0x30. | 0x60 (integer, as the A/D value event). |
| Sync only answered sensor index 0xF_ (everything). | Sensor index 0x0_, 0x1_ and 0x2_ report A/D values, measurements or the I/O state, as in the manual. |
| The I/O direction was not set from the saved register at start. | It is. |
| The manual said measurement = k × A/D value + m. | The firmware used k × voltage + m, which is kept (with the defaults the measurement is the voltage). The manual is corrected. |
| The manual gave the measurement data coding as `0b011uuiii`. | `0b101uuiii`, float. |
| The MDF decision matrix listed the actions of another module, and named the measurement report interval of channel 0 `ch0_report_interval`. | The Vilnius actions, and `ch0_measurement_report_interval`. |

[filename](./bottom-copyright.md ':include')
