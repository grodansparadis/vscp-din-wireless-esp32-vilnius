# Building and flashing the firmware

The firmware is an [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/) project in the `firmware` folder. It needs ESP-IDF 6.0 or later. The VSCP code ([vscp-firmware](https://github.com/grodansparadis/vscp-firmware)) is fetched when the project is configured, and the MQTT client and cJSON come from the ESP component registry.

## Build

```bash
git clone https://github.com/grodansparadis/vscp-din-wireless-esp32-vilnius.git
cd vscp-din-wireless-esp32-vilnius/firmware
cp sdkconfig.defaults.local.example sdkconfig.defaults.local   # Wi-Fi only: set SSID and password
idf.py set-target esp32s3        # or esp32, esp32c3, esp32c6 ...
idf.py build
```

`sdkconfig.defaults.local` is not committed, so the Wi-Fi password stays on your computer. When you change it, delete `sdkconfig` (or run `idf.py reconfigure`) so the new values are used.

For a local checkout of vscp-firmware use

```bash
idf.py -DFETCHCONTENT_SOURCE_DIR_VSCP_FIRMWARE=/path/to/vscp-firmware build
```

### Targets

The GPIO defaults change with the target (see [Hardware](./hardware.md)):

| Target | Defaults |
| ------ | -------- |
| `esp32s3` | The Vilnius ESP32-S3 board. A/D channels on GPIO4-7 (ADC1), I/O on GPIO15/16. The log is on UART0 and on the USB serial/JTAG port. |
| `esp32` | Free pins on an ESP32 DevKit (ESP32-WROOM-32). A/D channels on GPIO36, 39, 34, 35. Flash and log over the USB-UART chip on the DevKit. |
| `esp32c3` | An ESP32-C3 DevKit. A/D channels on GPIO0, 1, 3, 4. CAN is on the UART0 pins, so the log is on the USB serial/JTAG port only (`sdkconfig.defaults.esp32c3`). |

For other targets set the A/D channel GPIOs to ADC1 pins of that chip in menuconfig. A pin that is not an ADC1 pin is reported in the log at start, and the channel reads 0.

## Flash

Connect the USB port and run

```bash
idf.py -p /dev/ttyACM0 flash monitor
```

The monitor shows what the module does:

```
I (312) main: Vilnius A/D module, transport CAN
I (322) adc: A/D channel 0: GPIO4 (ADC1 channel 3)
...
I (332) can: CAN4VSCP at 125 kbit/s, TX GPIO10 RX GPIO11
I (342) vilnius: VSCP Level I (CAN) node, nickname 0xffff
```

or, on Wi-Fi,

```
I (312) main: Vilnius A/D module, transport Wi-Fi
I (1890) main: Got IP address 192.168.1.50
I (1900) link: VSCP link protocol server on port 9598
I (1900) udp: UDP: port 33333, events to 255.255.255.255
I (1900) udp: Multicast: group 224.0.23.158 port 44444
```

The module has no VSCP bootloader (the standard register for the bootloader algorithm reads 0xFF). Update the firmware over USB or serial as above.

## Settings (menuconfig)

`idf.py menuconfig` → **VSCP Vilnius A/D module**:

| Setting | Default | |
| ------- | ------- | - |
| Transport on first start | CAN | Used when the module starts with an empty flash. After that the transport is in register 81 (page 0) |
| MDF URL | `eurosource.se/vilnius_esp32.xml` | Max 32 characters, without `http://` |
| Board | Pins for the target | GPIO for each A/D channel (ADC1 pins, -1 = none), the input divider (2000 = 1:2), the I/O channels (-1 = none) and their pull-up, the status LED (-1 = none), the init button and CAN. See [Hardware](./hardware.md) |
| Wi-Fi | | SSID, password, and the nickname used for CLASS1.PROTOCOL register access over Wi-Fi (0x10) |
| VSCP link protocol | On, port 9598, user `vscp`, password `secret`, 3 clients | |
| UDP | On, port 33333, to 255.255.255.255 | |
| Multicast | On, 224.0.23.158 port 44444, TTL 1 | |
| MQTT | Off | Broker URI, user, password, publish topic `vscp/{guid}/{class}/{type}`, subscribe topic `vscp/{guid}/in` |
| Time | SNTP from pool.ntp.org | Timestamps in events (Wi-Fi) |

Both transports are always in the firmware; the settings for the one not in use are just not used.

> **Security.** Change the link protocol password before the module goes on a network you share with others: anyone who can log in can change the registers and set the outputs. UDP and multicast have no login at all: any host on the local network can send events to the module, including register writes. On a network you do not trust, turn UDP and multicast off in menuconfig and use the link protocol or MQTT (with a broker that needs a login).

## Erase the settings

All registers are kept in flash (NVS). To start over with the defaults and the transport chosen in menuconfig:

```bash
idf.py -p /dev/ttyACM0 erase-flash flash
```

Restoring the defaults with VSCP (the GUID reset sequence, or *drop nickname* with the restore flag) resets the registers, makes both I/O channels low outputs and clears the alarms, but keeps the transport. The nickname is kept by the GUID reset sequence; *drop nickname* drops it, as its name says, unless its keep-nickname flag is set.

## Host test

The register, A/D, alarm, I/O and decision matrix code can be tested on a PC, without a module. `firmware/test/host` builds `vilnius.c` with the vscp-firmware code and stubs for ESP-IDF (the A/D readings are set by the test). It needs CMake and gcc or clang; run it in a shell where ESP-IDF is not activated:

```bash
cd firmware/test/host
cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure
```

[filename](./bottom-copyright.md ':include')
