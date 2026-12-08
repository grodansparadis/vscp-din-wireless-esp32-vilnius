# FAQ - Frequently Asked Questions

**The LED keeps blinking fast on CAN.**
The module is looking for a nickname and gets no answer. Check that there is at least one more node on the bus, that the bus is terminated at both ends, and CANH/CANL.

**The LED blinks slowly.**
The transport is Wi-Fi and the module can not connect. Check the SSID and password in the firmware. To go back to CAN, hold the init button for more than ten seconds.

**An A/D channel always reads 0.**
The channel has no GPIO, or the GPIO is not an ADC1 pin (the log at start tells). On the ESP32, ADC2 can not be used with Wi-Fi.

**The A/D value is a few steps off.**
The ESP32 ADC is less exact than the PIC ADC, mostly close to 0 V and 5 V. Check the divider setting in menuconfig, and calibrate the measurement with k and m. See [Hardware](./hardware.md).

**I get no A/D or measurement events.**
The report intervals are 0 (off) after the first start. Write an interval in milliseconds to page 0, registers 27-34 or 55-62.

**The measurement event has the wrong value.**
Check k and m (floats, MSB first, on page 1) and bit 3 of the channel control (A input). The measurement is k × voltage + m, with voltage = A/D value × 5 / 1023.

**An alarm is sent only once.**
That is how it works: it is sent again after the value has gone back past the set point by the hysteresis (default 200, about 1 V). Lower the hysteresis for a smaller band. See [Alarms](./alarms.md).

**An I/O input sends no events.**
Set bit 4 (I/O 0) or 5 (I/O 1) of register 79 as well as the direction bit. An input without a pull-up floats: turn the pull-up on in menuconfig or add one.

**SET does nothing on an I/O channel.**
The channel is an input. The value is kept and set when the channel becomes an output. See [I/O channels](./io.md).

**I can not read the decision matrix over Wi-Fi with register reads.**
It is on page 2. Over Wi-Fi use extended page read/write, or the Level II addresses 0x200-0x21F. See [Transports](./transports.md).

**My decision matrix row does nothing.**
Check that bit 7 of the flags is set, the class and type masks and filters, and the parameter (bit 0 = I/O 0, bit 1 = I/O 1). With the zone/subzone flags set, the event must have the module zone and subzone (or 255) in bytes 1 and 2.

**Can I use the MDF of the CAN4VSCP Vilnius?**
The registers are the same, but its decision matrix section lists the wrong actions. Use `vilnius_esp32.xml`.

**Can I use both CAN and Wi-Fi at the same time?**
No, one transport at a time. To bridge a CAN4VSCP bus to Wi-Fi use a gateway such as the [Frankfurt Wi-Fi](https://github.com/grodansparadis/can4vscp-frankfurt-wifi).

**How do I update the firmware?**
Over USB or serial with `idf.py flash`. See [Building and flashing](./firmware.md).

[filename](./bottom-copyright.md ':include')
