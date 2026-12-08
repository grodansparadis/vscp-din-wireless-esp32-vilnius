# Vilnius A/D module for the ESP32

**Document version:** ${/var/document-version} - ${/var/creation-time}
[HISTORY](./history.md)

![Vilnius](./images/vilnius2_small.png)

Vilnius is a general module with four A/D channels for 0-5 V and two digital I/O channels that can be inputs or outputs.

- The **A/D channels** are read as 10-bit values, 0-1023 for 0-5 V, and can be **reported periodically** as A/D values, or as a **measurement** in any unit: *measurement = k × voltage + m*, sent as a floating point value in the CLASS1.MEASUREMENT event you choose.
- Each channel has a **low and a high alarm** with hysteresis, and keeps the **lowest and highest value** it has read.
- The two **I/O channels** send On/Off (or TurnOn/TurnOff) events when an input changes, and are set as outputs by a register or by other nodes' events through the **decision matrix** (SET, CLR, TOGGLE).
- Status reports can be asked for with [CLASS1.CONTROL, Sync](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.control?id=type26) or by the decision matrix (STATUS, STATUSALL).

This is the ESP32 version of the [CAN4VSCP Vilnius module](https://github.com/grodansparadis/can4vscp-vilnius). It has the same registers, events and decision matrix as the CAN4VSCP Vilnius, so setups and tools made for it also work here (see [the differences](./differences.md)). The module talks VSCP over one of two transports:

| Transport | VSCP level | How |
| --------- | ---------- | --- |
| **CAN** | Level I | On a CAN4VSCP bus at 125 kbit/s, like all CAN4VSCP modules. The module gets its nickname by nickname discovery. |
| **Wi-Fi** | Level II | VSCP link protocol (TCP/IP), UDP, multicast and MQTT, all at the same time. |

You choose the transport in a register, with the init button, or when you build the firmware. See [Transports](./transports.md).

* [Repository for the module](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius)
  * This manual is available [here](https://grodansparadis.github.io/vscp-din-wireless-esp32-vilnius/)
  * Firmware source is in the [firmware](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius/tree/main/firmware) folder
  * [MDF for the module](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius/tree/main/mdf)

## The raw facts

| Parameter | Value |
| --------- | ----- |
| Hardware | ESP32-S3-WROOM-1. The firmware also runs on the ESP32, the ESP32-C3 and other ESP32 chips with a TWAI (CAN) controller |
| Firmware version | 1.1.0 |
| Supply voltage | +9 to +28 V DC |
| A/D channels | Four, 0-5 V (1:2 divider to the ESP32 ADC1), read every 10 ms, reported as 10-bit values 0-1023 |
| I/O channels | Two 3.3 V digital I/O, each an input or an output |
| CAN | CAN4VSCP, 125 kbit/s, 29-bit identifiers, VSCP Level I |
| Wi-Fi | 2.4 GHz, VSCP Level II: link protocol (port 9598), UDP (port 33333), multicast (224.0.23.158:44444), MQTT |
| Decision matrix | Four rows (Level I format) on register page 2 |

## VSCP

![VSCP logo](./images/logo_100.png)

VSCP is a free and open automation protocol for IoT and m2m devices. Visit [the VSCP site](https://www.vscp.org) for more information.

**VSCP is free.** Placed in the **public domain**. Free to use. Free to change. Free to do whatever you want to do with it. VSCP is not owned by anyone. VSCP will stay free and gratis forever.

The specification for the VSCP protocol is [here](https://grodansparadis.github.io/vscp-doc-spec/#/).

VSCP documentation for various parts can be found [here](https://docs.vscp.org/).

If you use VSCP please consider contributing resources or time to the project ([https://github.com/sponsors/grodansparadis](https://github.com/sponsors/grodansparadis)).

## Buy a module

<img src="./images/grodan_logo.png" alt="Grodans Paradis AB" width="200"/>

Ready made modules can be bought from [Grodans Paradis AB](https://www.grodansparadis.com).

## Document license

This document is licensed under [Creative Commons BY 4.0](https://creativecommons.org/licenses/by/4.0/) and can be freely copied, redistributed, remixed, transformed, built upon as long as you give credits to the author.

[filename](./bottom-copyright.md ':include')
