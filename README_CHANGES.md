# Changes in vscp-din-wireless-esp32-vilnius

Every change that goes into a release is listed here, newest release first.
Add each change under **Unreleased** when it is made. When a release is
tagged, rename **Unreleased** to the version and date, and start a new
**Unreleased** section above it.

## Unreleased

- Docs: link to the documentation at the top of the README
- Added a GitHub Actions build (firmware and host test) and its badge in the README.
- ESP32 firmware for the Vilnius A/D module, with selectable CAN (CAN4VSCP,
  Level I) or Wi-Fi (Level II: link protocol, UDP, multicast, MQTT) transport.
  Same register map (pages 0-2), events and decision matrix as the CAN4VSCP
  Vilnius 1.0.4; new transport register (page 0, register 81). A/D channels
  on ESP32 ADC1 with calibration, scaled to 0-1023 for 0-5 V. Targets the
  ESP32-S3, with GPIO defaults also for the ESP32 and ESP32-C3.
- Fixes from the PIC firmware: decision matrix flags read from the
  originating address byte, page 2 (decision matrix) not writable, page 1
  EEPROM overlap, A/D value registers writable, alarm zone/subzone and alarm
  status bits, A input not doubled, measurement float sent little endian,
  class bit 8 added 512, I/O value data coding, Sync only for index 0xF_,
  I/O direction not set at start. MDF errors corrected.
- MDF `mdf/vilnius_esp32.xml` and a docsify user manual in `docs`.
- Host test of the A/D, alarm, I/O, register and decision matrix code
  (`firmware/test/host`, CMake/CTest, runs on a PC).
- Initial commit (76a64a6)

No release has been tagged yet.
