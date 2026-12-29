# Stamp Phone verification

## iPhone result

One p4.8 run with an iPhone in portrait Safari completed all 100 press and release pairs. The mirror measured 332 × 720. The test reported a P95 of 0.19 pt and a maximum of 0.21 pt after compensating for a 62 pt top inset. There were 303 HID reports, three for the center reference and three for each of the 100 measurements. The board reported zero lost frames and zero decoder errors at the end of the run.

The same boot recorded 13 queue and two frame rejections before HID dispatch. The controller waits for a newer checked frame when it knows the board did not send a touch. A new HTTP request after a lost acknowledgment could cause a duplicate press, so the controller waits for the phone marker and report counter instead.

These measurements characterize relative placement inside the grid. They do not establish absolute vertical accuracy, performance at the edges, system controls, landscape behavior on hardware or recognition of a target by an agent.

The published source uses the p4.8 input and receiver code with a self-contained SDK layout and device-independent console links. The public build is labeled `1.0.0-p4.8-public`. The iPhone result and board startup measurements below are from the original p4.8 deployment.


## Public build

The public tree built from its checked-in defaults and lock file with ESP-IDF v5.5.4. The 2,070,736-byte app passed esptool checksum and validation hash checks. The local C tests, browser controller tests, two-page 100-point simulation and all 102 optical states passed. The published build was not installed on the field unit.

## Reproducing the pause

A p4.7 field run stopped with 15 accepted measurements and 78 cumulative HID reports. The run started at 30 reports. The additional 48 reports correspond to one center reference and 15 measured taps. The receiver eventually logged 1,732 input frames and 1,732 decodes with zero lost frames and zero decoder errors. The phone's old color marker indicated that it expected tap 16. The previous controller had already left its test state. Its transient error could disappear after six seconds.

Rejecting tap 16 before HID submission in simulation reproduced the same counts and disappearing message on p4.7. That version did not log the specific cause of the interruption. The simulation demonstrates one way to reproduce the failure. It cannot establish which event ended the field run.

## p4.8 build and validation

- Built the ESP32-P4 application with ESP-IDF v5.5.4. esptool validated the checksum and image hash. The 2,070,608-byte app fits the dedicated 8,519,680-byte app partition. The controller and phone pages in the image match their source files byte for byte. The 191-byte composite mouse and digitizer descriptor is identical in the p4.7 and p4.8 binaries.
- The C tests compiled the actual touch function against a recording BLE stub. They covered 10,001 coordinate pairs, rotation, lift coordinates, clearing slots, held input, stale requests, failures at each transmission and an interrupted link. Additional tests exercised all six pre-dispatch rejection reasons and the age and frame boundaries.
- Chromium exercised the EspHub and direct LAN controllers at widths of 390 and 1280 with simulated board responses. The checks covered session authorization and revocation, preview, mouse input, portrait and both landscape directions, padding, margins, drags, interrupted connections and single-request manual taps.
- Two local browser pages used a 393 × 852 CSS screen, an 88-point top inset and 332 × 720 mirrored JPEGs. A frozen progress marker prevented a second press after an uncertain first attempt. A fresh run simulated pre-HID rejection at steps 16, 35 and 75, two temporarily unreadable images, a lost HTTP response after delivery of tap 38 and a manual pause and resume after step 41. The phone model accepted one reference and 100 different measured positions exactly once.
- A separate test rendered all 102 marker states with a 62-point top inset. All 102 progress codes and page markers survived downscaling to 332 × 720, H.264 encoding at CRF 29, decoding and JPEG 4:2:2 compression. This is a software codec test.

The browser tests deliver simulated touches at the requested positions. Physical accuracy is measured separately using Safari on an actual phone.

## Hardware after the update

On 2026-12-29 EspHub confirmed that the application OTA on the Stamp-P4X and Stamp-AddOn C6 succeeded. The OTA digest matched the local application image. The board rebooted into 1.0.0-p4.8 with the original launcher. Startup reported active mDNS advertising, successful local RTSP OPTIONS and HTTP status checks, a ready Bluetooth link and a digitizer subscription. The HID report counter was zero. Wi-Fi power saving was off.

| H.264 reference | Frame matches | Hardware JPEGs | First decode | P95 decode | Errors |
|---|---:|---:|---:|---:|---:|
| 640 × 420 | 24/24 | 24 | 175 ms | 80 ms | 0 |
| 1094 × 718 | 24/24 | 24 | 384 ms | 162 ms | 0 |

These are short startup checks on reference frames. They do not exercise an iPhone end to end.
