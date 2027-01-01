# vscp-din-wireless-esp32-vilnius

[![Build](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius/actions/workflows/build.yml/badge.svg)](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius/actions/workflows/build.yml)

**Documentation:** [docs](docs/README.md)

Version 2 of the Vilnius A/D module: the [CAN4VSCP Vilnius](https://github.com/grodansparadis/can4vscp-vilnius) on an ESP32-S3, with CAN **or** Wi-Fi.

Vilnius has four A/D channels for 0-5 V (0-10 V on the A input) and two digital I/O channels that can be inputs or outputs. The A/D channels are reported periodically as A/D values, or as measurements in any unit (k × voltage + m, as a float), have low and high alarms with hysteresis, and keep their lowest and highest values. The I/O inputs send On/Off or TurnOn/TurnOff events; the outputs are set by a register or by other nodes' events through the decision matrix (SET, CLR, TOGGLE, STATUS, STATUSALL). It has the same registers, events and decision matrix as the CAN4VSCP Vilnius.

The transport is selectable (register, init button or menuconfig):

- **CAN** - a VSCP Level I node on a CAN4VSCP bus (125 kbit/s, nickname discovery)
- **Wi-Fi** - a VSCP Level II node: VSCP link protocol (TCP/IP), UDP, multicast and MQTT

## Documentation

* [User manual](https://grodansparadis.github.io/vscp-din-wireless-esp32-vilnius/) (the `docs` folder, made with [docsify](https://docsify.js.org))

## Project files

| Folder | |
| ------ | - |
| `firmware` | ESP-IDF (6.0 or later) firmware. See [Building and flashing](docs/firmware.md) |
| `mdf` | Module Description File, `vilnius_esp32.xml` |
| `docs` | User manual (docsify) |

## Quick start

```bash
cd firmware
cp sdkconfig.defaults.local.example sdkconfig.defaults.local   # Wi-Fi: set SSID and password
idf.py set-target esp32s3
idf.py build flash monitor
```

To view the manual locally: `npx docsify-cli serve docs`.

Part of the [VSCP Project](https://www.vscp.org).

Copyright 2015-2027 (C) Åke Hedman, [Grodans Paradis AB](https://www.grodansparadis.com).
Licensed under the MIT License. See the LICENSE file.

## Manual as PDF

The whole manual is available as a PDF:
[vscp-din-wireless-esp32-vilnius.pdf](https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius/releases/download/docs-latest/vscp-din-wireless-esp32-vilnius.pdf) (latest, made from the docs on main).
Every release includes the PDF manual of its own version, made by the
**PDF manual** workflow; see [docs/tools/README.md](docs/tools/README.md).
