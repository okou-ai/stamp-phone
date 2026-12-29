# Third-Party Notices

This project was assembled for local ESP32-P4 development board use. Review all
license and patent obligations again before publishing binaries, source
archives, products, demos, or commercial firmware.

## Espressif Components

- ESP-IDF 6.2, configured through the developer's local ESP-IDF installation.
- ESP32-P4 Function EV Board BSP: `espressif/esp32_p4_function_ev_board`
- ESP-UI, LVGL, `esp_wifi_remote`, `esp_hosted`, `mdns`, `esp_codec_dev`, and
  related managed components resolved in `dependencies.lock`.

These components are pulled from Espressif's component registry or ESP-IDF and
retain their upstream license terms.

## Migrated From Local S31 Project

Copied AirPlay-related components only from the local S31 treadmill console
reference project used during board bring-up.

Included:

- `components/playfair`
- `components/ed25519_donna`
- `components/s31_openh264`
- AirPlay receiver implementation refactored into `components/mirror_airplay`

Excluded:

- Treadmill protocol and device control.
- S31 console business logic.
- S31 board-specific UI and service layers.

## OpenH264

`components/s31_openh264` includes Cisco OpenH264-derived decoder sources and
keeps `components/s31_openh264/LICENSE.openh264`.

## PlayFair / FairPlay Compatibility

`components/playfair` is used for legacy AirPlay/FairPlay compatibility. The
copied S31 source does not include a complete standalone license notice in this
project tree. Verify the original source and license before redistribution.

## ed25519-donna

`components/ed25519_donna` is the Ed25519/Curve25519 implementation migrated
with the S31 AirPlay stack. The copied source does not include a complete
standalone license notice in this project tree. Verify the original upstream
license before redistribution.

## YDScreenShare References

The local YDScreenShare project was used as a design reference for RAOP audio
buffering and AAC decode flow. The current build includes the decoder-side
FDK-AAC subset under `components/fdk_aac`; keep its `NOTICE` and
`MODULE_LICENSE_FRAUNHOFER` materials and perform a separate AAC patent/license
review before any release or commercial use.

## External Design References

- UxPlay: https://github.com/FDH2/UxPlay
- RPiPlay: https://github.com/FD-/RPiPlay
- Shairport Sync: https://github.com/mikebrady/shairport-sync

These projects were used for behavioral comparison and protocol orientation.
Their source code has not been directly imported into this build unless
explicitly stated elsewhere.
