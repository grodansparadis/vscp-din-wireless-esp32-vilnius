# Hardware

## Most current information

You find the most current information about the module in its repository <https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius>.

> The Vilnius board for the ESP32-S3 is to be designed. Until it is ready the firmware runs on an ESP32-S3 (or ESP32) DevKit with a voltage divider on each A/D input and a 3.3 V CAN transceiver such as the SN65HVD230/232. The schematic of the [CAN4VSCP Vilnius](https://github.com/grodansparadis/can4vscp-vilnius) shows the input circuits it will be based on.

## The board

The board is planned to have

- an ESP32-S3-WROOM-1 module (native USB for flashing and the log)
- four A/D inputs for 0-5 V, each with a 1:2 divider and protection to an ADC1 pin, and an "A" input for 0-10 V (see below)
- two I/O channels with protection
- a 3.3 V CAN transceiver with a bus protector and a 120 Ω terminator on a jumper
- a switching regulator for +9 to +28 V in, so the module can be powered over the CAN4VSCP bus
- a status LED, a power LED and an init button

## GPIO use

These are the defaults in the firmware (`idf.py menuconfig` → *VSCP Vilnius A/D module* → *Board*). Every pin can be changed there. An A/D channel or I/O channel set to -1 has no GPIO: an A/D channel then reads 0, an I/O channel is only a register bit.

| Use | CAN4VSCP Vilnius (PIC18F26K80) | ESP32-S3 (default) | ESP32 | ESP32-C3 |
| --- | ------------------------------ | ------------------ | ----- | -------- |
| A/D channel 0 | AN3 | GPIO4 (ADC1_CH3) | GPIO36 (ADC1_CH0) | GPIO0 (ADC1_CH0) |
| A/D channel 1 | AN2 | GPIO5 (ADC1_CH4) | GPIO39 (ADC1_CH3) | GPIO1 (ADC1_CH1) |
| A/D channel 2 | AN1 | GPIO6 (ADC1_CH5) | GPIO34 (ADC1_CH6) | GPIO3 (ADC1_CH3) |
| A/D channel 3 | AN0 | GPIO7 (ADC1_CH6) | GPIO35 (ADC1_CH7) | GPIO4 (ADC1_CH4) |
| I/O channel 0 | RC5 | GPIO15 | GPIO25 | GPIO5 |
| I/O channel 1 | RC4 | GPIO16 | GPIO26 | GPIO6 |
| Status LED (lit when high) | RC1 | GPIO2 | GPIO2 | GPIO7 |
| Init button (low when pressed) | RC0 | GPIO0 | GPIO0 | GPIO9 |
| CAN TX (transceiver D) | RB2 | GPIO10 | GPIO21 | GPIO21 (UART0 TX) |
| CAN RX (transceiver R) | RB3 | GPIO11 | GPIO22 | GPIO20 (UART0 RX) |
| USB D-/D+ (flashing, log) | | GPIO19/20 | | GPIO18/19 |

### ESP32-S3

The A/D channels are on ADC1, which works together with Wi-Fi. The pin choice keeps away from the strapping pins that matter (GPIO3, 45, 46), the USB pins (19, 20), UART0 (43, 44) and the pins the flash and PSRAM use (26-37). GPIO0 is the boot strapping pin: holding the init button while the module is reset starts the ROM download mode, as the BOOT button on the DevKits.

### ESP32

GPIO34-39 are input only and on ADC1, a good fit for the A/D channels. ADC2 can not be used together with Wi-Fi on the ESP32, so the A/D channels must be on GPIO32-39. GPIO0 and GPIO2 are strapping pins; the init button on GPIO0 is the BOOT button on most DevKits.

### ESP32-C3

- ADC1 is GPIO0-4. GPIO2 is a strapping pin and is not used.
- CAN uses the UART0 pins, so the log is on the USB serial/JTAG port only (`sdkconfig.defaults.esp32c3`).
- GPIO8 and GPIO9 are strapping pins. The init button is GPIO9, the BOOT button on the C3 DevKits: holding it at reset starts the ROM download mode.

## A/D inputs

The ESP32 ADC is read at 12 dB attenuation, which covers about 0-3.1 V at the pin. A 5 V input needs a divider: with the default 1:2 divider (for example 10 kΩ/10 kΩ) 0-5 V at the input gives 0-2.5 V at the pin. The firmware multiplies the pin voltage by the divider (menuconfig *A/D input divider x 1000*, default 2000) and scales the result as the CAN4VSCP Vilnius does: **0-5 V gives 0-1023**. Inputs over 5 V read 1023.

- The reading is calibrated with the calibration data in the chip (curve or line fitting), when the chip has it. Each reading is the mean of eight conversions.
- The ESP32 ADC is not very linear close to 0 V and close to full scale, and less exact than the 10-bit ADC of the PIC. Use the k and m constants to calibrate a channel against a known voltage, see [A/D channels](./adchannels.md).
- **0-10 V ("A" input).** The CAN4VSCP Vilnius has a second input on each channel, *A*, with a divider that halves the voltage, so 0-10 V reads as 0-5 V. Set bit 3 of the channel control register when the A input is used, and the reading is doubled (0-2046 for 0-10 V) before it is used. On a DevKit use a 1:4 divider for 0-10 V to the pin and set the bit.
- Never put more than 3.3 V on an ESP32 pin. Protect inputs that come from outside the box, for example with a series resistor and clamp diodes.

## I/O channels

The I/O channels are **3.3 V logic**, straight on the ESP32 pins (the CAN4VSCP Vilnius had 5 V I/O). An input reads high over about 2.5 V. Use a level shifter or a resistor divider for 5 V signals, and a driver for relays.

- An input has no pull-up by default, as on the CAN4VSCP Vilnius. Turn on *Pull-up on I/O channels that are inputs* in menuconfig for a switch or an open collector to ground.
- At start the channels are set from the saved I/O control register: outputs low, or inputs.

## Connectors

### CAN and power

| Pin | Use |
| --- | --- |
| 1 | GND |
| 2 | CANL |
| 3 | CANH |
| 4 | +9 to +28 V DC |

See [Connecting to a CAN4VSCP bus](./connecting.md) for the bus cabling.

### USB

The ESP32-S3 and ESP32-C3 have a USB serial/JTAG port on the module. It is used to flash the firmware and to see the log.

### Terminator

Put a jumper on the terminator header to connect the 120 Ω terminator between CANH and CANL, when the module is at one end of the bus.

[filename](./bottom-copyright.md ':include')
