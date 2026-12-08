# Getting started

## You need

- The Vilnius board, or an ESP32-S3 (or ESP32) DevKit with a voltage divider on each A/D input and a CAN transceiver (CAN) or not (Wi-Fi only).
- A +9 to +28 V DC power source. On a CAN4VSCP bus the module is powered over the bus.
- For CAN: at least one more CAN4VSCP node or a CAN interface on the bus, for example a [Frankfurt](https://github.com/grodansparadis/can4vscp-frankfurt-wifi) gateway or a USB CAN adapter. A single node can not talk by itself on a CAN bus.
- For Wi-Fi: a 2.4 GHz Wi-Fi network.
- A computer with [VSCP Works](https://github.com/grodansparadis/vscp-works-qt), the VSCP daemon or just `telnet`/`nc` (Wi-Fi).

## First start

1. [Build and flash the firmware](./firmware.md). Set the Wi-Fi network if you want to use Wi-Fi.
2. Power the module. The status LED shows what it does:

   | LED | CAN | Wi-Fi |
   | --- | --- | ----- |
   | Fast blink (100 ms) | Looking for a nickname | |
   | Slow blink (500 ms) | | Connecting to the Wi-Fi network |
   | On | Running | Connected |
   | Very fast blink (50 ms) | Init button held more than 10 s: release to change transport | same |

3. On **CAN** the module starts with nickname discovery the first time, as all CAN4VSCP modules. It keeps the nickname it gets.
4. On **Wi-Fi** the serial monitor shows the IP address, and the module answers on port 9598 (VSCP link protocol).

After the first start no events are sent periodically, the alarms are off, both I/O channels are outputs and low, and the decision matrix is empty. The A/D channels are read all the time, and their values can be read in the registers.

## Try it over Wi-Fi

```
$ telnet 192.168.1.50 9598
Welcome to the VSCP Vilnius A/D module (ESP32)
...
+OK
user vscp
+OK - User name accepted, password please
pass secret
+OK - Ready to work.
```

Read the A/D value of channel 0 (registers 19 and 20, MSB first) on node 0x10, the default nickname on Wi-Fi:

```
send 0,0,9,0,,0,-,0x10,19
send 0,0,9,0,,0,-,0x10,20
retr 2
```

The module answers with CLASS1.PROTOCOL, Read/Write response (0, 10): the register and its value.

Now let it report the channel by itself. Write 1000 ms (0x03E8) to the A/D report interval of channel 0 (registers 27 and 28):

```
send 0,0,11,0,,0,-,0x10,27,0x03
send 0,0,11,0,,0,-,0x10,28,0xE8
rcvloop
```

Each second the module sends CLASS1.DATA, A/D value (15, 2) with `0x60,0,0,MSB,LSB`. Write 0 to the registers to stop it.

For a value in volts, use the measurement event instead: write the interval to registers 55 and 56, and the module sends CLASS1.MEASUREMENT, Electrical potential (10, 16) with the voltage as a floating point value. See [A/D channels](./adchannels.md) to scale it to another unit.

### The decision matrix

The decision matrix is on register page 2. Over Wi-Fi the easiest way to write it is the [extended page write](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.protocol?id=type38) (CLASS1.PROTOCOL, type 38: nickname, page MSB, page LSB, register, up to four values). Row 1 is registers 0-7 on page 2. This row sets I/O 0 high for a CLASS1.CONTROL, TurnOn (30, 5):

```
send 0,0,38,0,,0,-,0x10,0,2,0,0x00,0x80,0xff,0x1e
send 0,0,38,0,,0,-,0x10,0,2,4,0xff,0x05,0x01,0x01
```

Flags 0x80 = row enabled. Action 1 is SET, and the parameter 0x01 is I/O 0 (bit 0). Send the TurnOn:

```
send 0,30,5,0,,0,-,0,0,0
```

I/O 0 goes high. See [Decision matrix](./decisionmatrix.md) for all actions.

## Try it on CAN

Use VSCP Works with a CAN interface (or a Frankfurt gateway). *Scan* finds the module and loads the [MDF](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius/tree/main/mdf), so registers can be read and set by name (also the 16-bit and floating point values, as [remote variables](./remotevar.md)), and the decision matrix rows can be edited in the decision matrix editor. The node is a normal CAN4VSCP Level I node and can be set up as a CAN4VSCP Vilnius.

## Change the transport

Hold the init button for more than ten seconds (the LED blinks very fast) and release it. The module saves the other transport and restarts. Or write 0 (CAN) or 1 (Wi-Fi) to register 81 on page 0 and restart the module. See [Transports](./transports.md).

[filename](./bottom-copyright.md ':include')
