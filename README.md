# Stamp Phone for M5Stack Stamp-P4X

[中文开发与 OTA 指南](HANDOFF.zh-CN.md) · [Build and deploy](#build-and-deploy) · [Test results](TESTS.md) · [License](LICENSE)

Mirror an iPhone to a browser and click the image to send a Bluetooth touch at that location. The [Stamp-P4X with Stamp-AddOn C6 For P4](https://esphub.ai/boards/m5stack/stamp-p4x) runs the receiver and controller without a display or a separate host service.

| Path | How it works |
| --- | --- |
| Display | AirPlay over Wi-Fi → H.264 decode on the P4 → hardware JPEG → browser |
| Touch | Browser image coordinates → orientation and frame checks → BLE HID digitizer |
| Maintenance | EspHub Bootloader and SDK → app-only OTA |

The C6 provides Wi-Fi and BLE over SDIO. The receiver requests 640 × 420 at 5 fps. The sender chooses the actual stream. The board discards audio and does not support protected media. EspHub MCP manages the firmware. This project does not provide a phone-control MCP server.

A portrait Safari run on p4.8 confirmed **100/100** touches with **0.19 pt P95** and **0.21 pt maximum** relative error in the test grid. The measurement subtracts the top inset using a center reference. See [scope and limitations](TESTS.md).

Use your own phone on a trusted private network. The receiver advertises without a PIN and direct LAN mode uses unencrypted HTTP and WebSocket connections. Confirm the Bluetooth and AirPlay devices match before sending input.

## Try it

1. On another computer, sign in to [EspHub](https://app.esphub.ai/devices) and open the registered device's web page. Refresh an already open console after updating the firmware. Choose **局域网直连** for LAN mode on the same trusted Wi-Fi. The console redirects the current tab to the local address.
2. On the iPhone, turn on Settings → Accessibility → Zoom. Leave it at 1×. If the picture is enlarged, double-tap with three fingers to return to 1× without turning Zoom off. Connect **Stamp Mouse** in Settings → Bluetooth. AssistiveTouch is needed only for the separate mouse controls. iOS accepting an external digitizer in Zoom mode is community-observed behavior and may change.
3. In Control Center select Screen Mirroring → **Stamp P4X**. Confirm that the Bluetooth connection and the mirror belong to the same phone. The two links are independent. Check for **触摸 · 已就绪** in the controller. This confirms an encrypted connection and subscription, but the board cannot read the iPhone Zoom setting.
4. Try a large harmless button inside the portrait image. The black bars and any extra two JPEG columns are excluded. In landscape select which way the charging port faces. The aspect ratio alone cannot distinguish the two directions. Leave mouse dragging off. Only use full-screen mirrors. App-specific video, crop, overlays and an incorrect rotation can put touches in the wrong place.
5. Stop mirroring and check that the preview clears. Disconnect Bluetooth when finished. Use a trusted private network. The receiver advertises without a PIN and nearby Bluetooth pairing is possible when disconnected. Provisioning is separate. The repository contains no saved Wi-Fi data.

If an older pairing only enables the mouse, iOS may have cached the old report map. The firmware preserves the original mouse and boot handles and sends a service-change indication when a bonded connection lacks a touch subscription. If necessary, forget **Stamp Mouse** on the phone, open **如何测落点或重新配对** on the owner controller, confirm **允许替换旧配对**, and pair again within 60 seconds. This authorizes one repeat pairing request to replace that requesting peer's previous record. The board never clears all pairings.

## Measuring on the phone

After an update open a fresh owner console, select **局域网直连** and open the displayed `http://<board-ip>/probe` address on the iPhone in portrait Safari with page zoom at 100%. Mirror the same phone to Stamp P4X and check for **two** rows of colored bars. The older one-row page needs a reload. Select **测试 100 点** and confirm. Avoid touching the phone or switching apps during a run.

The test page has no network permissions or control credentials. Only the authenticated controller can request taps. It sends a center reference followed by 100 distinct taps. Safari advances the upper stripe after a trusted single-touch press and release with no large movement. The lower stripe contains a random 12-bit page marker to help detect an accidental reload. It is visible to anyone viewing the screen and cannot authenticate the phone. A small activity light prompts new frames even when progress pauses. Each tap requires both stripes on a newer frame, the same stream, dimensions and BLE connection, the expected report count and an empty receive queue.

Press Escape or **暂停测试** to pause. An in-flight tap may finish. If Safari displays **等待电脑继续**, check the persistent progress message on the controller. Keep both pages open and select **继续测试** when the controller is paused. Resume requires matching progress and connection state. If a touch was possibly sent and Safari has not acknowledged it, the controller refuses to repeat it. Check the phone before refreshing the test page to start over. A refresh discards measurements. After a disconnect, rotation or change of app, first verify both devices and restart with a fresh probe page.

The grid spans 9.5–90.5% horizontally and 32–68% vertically, outside the usual Safari toolbars. The center reference estimates the top toolbar offset. Error is the distance from the intended location in CSS points at default zoom using clientX and the corrected clientY. P95 is the 95th smallest error of 100. A constant vertical offset is absorbed by the reference. This measures consistency and scale in the tested area. It cannot prove absolute vertical registration, edge accuracy, or that a model selected the right control. A failure or early stop is not a passing result. Acceptance target is 100 matching press/release pairs, no unexpected input and P95 at or below 1 pt. Also check system controls manually.

## Touch protocol

The combined 191-byte report map keeps the relative mouse on ID 1. ID 2 is a two-slot Touch Screen digitizer with absolute axes from 0 through 10000. The 13-byte GATT notification fits the default ATT payload. A single tap uses one slot, holds for 50 ms, lifts at the same position and clears the slots after 15 ms. A failed release disconnects the same link to avoid a stuck contact. No press is retried. The touchpad remains a separate opt-in manual control.

The owner or a temporary LAN session can send `POST /api/tap` with `X-Stamp-Touch: 1` and a JSON object containing integer x, y, rotation, width, height, stream, seq, reports, touch and tick. X and Y are normalized to 0 through 10000 on the visible image before rotation. Use 0 for portrait, 90 for charging port right, 270 for left. The other seven fields come from the latest status for that frame. The JPEG includes its stream and sequence in X-Stamp-Frame. The server rejects a new connection, a changed report count, an old status tick, mismatched stream or dimensions and a queued decoder. Static mirrors can keep the same sequence while status is refreshed. With a moving image the server tolerates up to two frames of drift when the latest is under a second old. Receipt indicates BLE submission. Verify the result visually before taking another action. Do not replay an uncertain request. The old /api/point cursor-aiming route is retired.

A 409 JSON response with `ok=false`, `sent=false`, a matching `seq` and a `reason` certifies that this request stopped before BLE submission. The board records `phone.tap_block` with the reason. Only the running test can recheck a rejected point on a newer frame for `queue`, `frame` or `tick`. Other rejections pause the test. A lost reply or a possible BLE transmission requires visible progress on the same phone page plus exactly three new reports. The controller pauses if it cannot establish progress within the observation window. Manual taps remain single requests.

## Temporary LAN control

Use a trusted private network. LAN mode uses HTTP and WS without transport encryption. The local page is visible on the board's subnet. Opening the IP address by itself shows an authorization prompt. The button in the authenticated EspHub console issues a single-use ticket for 60 seconds over the SDK's loopback connection. A URL fragment transfers the ticket to the same tab. The page immediately removes it from the address bar and exchanges it for a fresh 128-bit key. Neither value goes into local storage. Use the link to the EspHub device list to reopen the correct authenticated console.

The key works for 30 minutes, only for the redeeming client's IP. Only the latest claimed session works. Choose **结束直连** to invalidate it immediately. A page refresh loses the in-memory key, so start again from the owner console. Rebooting clears grants and sessions.

The web page fetches status and JPEGs on port 80 with X-Stamp-Session. The mouse uses a separate server task on port 8081, with TCP_NODELAY and an authenticated WebSocket. Its first message authenticates the session. The server rechecks authorization for every message. HID reports use five-byte binary messages with signed dx, dy, wheel followed by the button mask and click value. Manual mouse commands require explicit user input. The browser allows up to four unacknowledged commands and coalesces adjacent moves within the HID range. It discards the pending queue on disconnect. The original EspHub path remains available.

For diagnostics the owner can use the authenticated EspHub device channel with op set to lan-grant and sha256 set to the lowercase SHA-256 digest of the ASCII ticket (32 lowercase hex characters from 16 random bytes). Send only the digest. This creates the same one-use grant as the owner console and replaces any pending ticket. Within 60 seconds, tests/lan.py HOST MAC reads the original ticket from standard input on the Mac, verifies the device, claims access, checks 60 ping round trips without issuing HID reports or fetching screenshots, and revokes the test session. Completing the claim replaces the current LAN session, so run this before connecting a browser.

## If the receiver is missing from Screen Mirroring

The phone needs local access to the board over Wi-Fi. Bluetooth pairing and the cloud controller work independently. The receiver publishes both `_airplay._tcp` and `_raop._tcp` on TCP port 7000. Both use the same host, device identity and feature flags. The advertised hostname ends with the final six hex digits of the C6 Wi-Fi address.

1. Open `http://<board-ip>:7000/check` in Safari. A plain text response confirms local TCP access. The page does not expose controls, preview images, settings or the board's status. If unavailable, check the current address and whether the network permits traffic between Wi-Fi clients.
2. Try `http://stamp-p4x-xxxxxx.local:7000/check` with the C6 suffix. If only the numeric address works, check local name resolution and multicast between the phone and board. Even a working hostname does not prove the service appears in the iOS picker.
3. Compare the authenticated status counters before and after a test. `checks` counts requests to the test page, `info` counts RTSP information queries and `setup` counts SETUP requests. All are cumulative for this boot across all LAN clients. The counters do not identify individual devices. A browser test does not start a mirroring session.

## Implementation

- The receiver hands Annex B access units to a six-entry FIFO with a 3 MiB byte budget. The worker on core 1 decodes reference frames in order. If an input is lost it waits for a fresh keyframe. Presentation skips intermediate JPEGs when behind. With an empty queue it publishes the most recent frame immediately. The JPEG limit is 512 KiB and the input-to-JPEG path supports even dimensions up to 1,228,800 pixels with each edge at most 2048.
- The OpenH264 wrapper calls FlushFrame when a successful low-delay decode has a picture waiting. The JPEG hardware consumes packed UYVY converted from strided I420 planes. For even input dimensions whose pixel count is not divisible by eight, the JPEG adds the final two edge pixels to each row to meet the P4 hardware decoder requirement. For example, 1094 × 718 becomes 1096 × 718 without cropping. The controller shows the original stream dimensions. The current snapshot is discarded on session end. The browser revokes its preview URL when the stream ends or the tab is hidden.
- Mouse reports require a connected, encrypted link and an active HID subscription. A held button is automatically released after 900 ms of input inactivity. The firmware does not move or click on pairing. HID delivery to the host stack does not prove that iOS acted on the event.
- Owner web routes are GET /api/status, GET /snapshot.jpg (204 if no frame) and POST /api/mouse. The POST takes JSON with optional integer dx, dy, wheel in −127…127, buttons in 0…7 or click in 1…2 and requires the X-Stamp-Mouse header set to 1. A click sends press and release. The web client does not replay commands after uncertain delivery.
- An EspHub device message containing `{"op":"status"}` returns counters only. The web page does not require MCP. This package does not run a separate MCP server.
- The controller reports measured decode time and arrival-to-decode latency in milliseconds. The latter excludes JPEG conversion, tunnel transfer and browser rendering. Input/output rates are measured over approximately two seconds. Frame counts and error totals are cumulative since boot.

## Build and deploy

The repository includes [EspHub SDK v9.6.3](https://github.com/esphub-ai/esphub-sdk/tree/v9.6.3) under `components/eh_agent`. Use [ESP-IDF v5.5.4](https://github.com/espressif/esp-idf/releases/tag/v5.5.4) with the ESP32-P4 tools installed. Activate that environment before running these commands. The first build downloads the managed dependencies in `dependencies.lock`.

```sh
git clone https://github.com/okou-ai/stamp-phone.git
cd stamp-phone
idf.py -D IDF_TARGET=esp32p4 app
python -m esptool --chip esp32p4 image_info --version 2 build/stamp-phone.bin
```

Both HTML pages are embedded in the app. Rebuild after changing them. Use a distinct `PROJECT_VER` for each deployment.

1. Check [My devices](https://app.esphub.ai/devices) in the owner's account. For a registered board, keep the installed launcher and network settings. A new account will not automatically inherit access. Registering it as a new device over USB erases the existing app, network settings and pairing.
2. For a new board, use a USB data cable and Chrome or Edge. On the [board page](https://esphub.ai/boards/m5stack/stamp-p4x), select **Flash**, **EspHub Bootloader** and **Connect USB**. Configure Wi-Fi, flash the board and confirm it comes online.
3. Use an authorized [EspHub MCP](https://api.esphub.ai/mcp) client to run `devices_get` and verify the target. Request `ota_prepare_upload` for `kind=app` and the exact file size. PUT **only** `build/stamp-phone.bin` with the supplied headers. Check for HTTP 201. Keep upload credentials and NVS files private.
4. If needed, use `bootloader_enter`. Wait for the correct board to be online with `info.role=bootloader`. Check its reported app capacity. Call `ota_install` with `kind=app` and the artifact URL from the upload. Verify `ota_get`, the image hash, the new boot session, the app version and `phone.ready`. See [EspHub instructions](https://esphub.ai/SKILL.md).
5. The reference partition table has an 8,519,680-byte app slot. Build warnings about the two smaller launcher slots are expected. Leave the launcher slots and partition table alone. Skip the USB flash suggestions printed by ESP-IDF, including `idf.py app-flash`. With this partition table the suggested 0x20000 address is the first launcher slot. Use app OTA to target the dedicated app partition.

## Tests

For local tests use a C11 compiler, Python 3, Node.js, FFmpeg with libx264 and Chromium. The browser tests use Playwright Core (tested with 1.65.1) and do not talk to a real phone.

```sh
npm install --no-save --package-lock=false playwright-core@1.65.1
python3 tests/reports.py
node tests/ui.mjs
node tests/point.mjs
node tests/optical.mjs
```

Each boot decodes 24 synthetic 640 × 420 frames and 24 synthetic 1094 × 718 frames. The clips are drawn from the earlier P4 simulation at q23, stored as little-endian packet length followed by H.264 Annex B. Each decoded I420 frame is compared against an FFmpeg Adler-32 reference. The first hardware JPEG of each clip is decoded again on the P4. The logged jpeg_mae10 is ten times the mean absolute byte error of the packed image, rounded down. The P95 timer covers OpenH264 only. These short tests cannot establish sustained performance with a real phone.

- Run `python tests/reference.py` with FFmpeg to reproduce main/reference.h.
- Run `node tests/ui.mjs` with playwright-core, Chromium and FFmpeg to test with simulated status, synthetic content and mocked mouse requests. CHROMIUM sets the browser path. PLAYWRIGHT_MODULE can specify the full path to playwright-core/index.mjs.
- Run `node tests/point.mjs` with the same Playwright setup for simulated taps, rotation, rejection, cancellation and a two-page optical feedback test. Run `python3 tests/reports.py` with a C11 compiler to check the firmware's touch packet and release logic against a recording HID stub, plus the pre-dispatch and frame checks.
- Run `node tests/optical.mjs` with Playwright and FFmpeg with libx264 to check both marker rows at all 102 states after H.264 and JPEG compression.
- Run `python3 tests/bonjour.py MAC` on a Mac on the same LAN, substituting the C6 station MAC shown by EspHub. This checks both service types, matching identities and TXT records, RTSP, the advertised display, the reachability page and the restriction on LAN controls. It sends no HID input and does not start mirroring.

## Credits and licenses

The combined report descriptor follows [IceScreenTouch](https://github.com/shinplaster/IceScreenTouch/tree/517849c9c72ab4dc483307c0c0a445ad1f8a1d76), Copyright (c) 2026 Shin-plaster. See third_party/IceScreenTouch-LICENSE. Its Safari probe and [MirrorHand measurements](https://github.com/trynewcoolstuff32/MirrorHand/blob/main/docs/adr/0009-touch-screen-and-keyboard.md) informed the test approach and dwell time.

Based on [ESP32 iPhone Agent](https://github.com/onehumanbeing/esp32-iphone-agent) by Henry Yuan. The screen receiver comes from revision 2ef94bb227b05b8e13e57ada78cf903f4a00b2d3. See third_party/NOTICE, third_party/LICENSE and components/receiver/airplay/LICENSE-GPL.md. The receiver is derived from UxPlay and RPiPlay. This combined project is distributed under GPL-3.0 with the upstream notices retained.

The OpenH264 decoder component and wrapper come from [ESP32-P4-AirPlay](https://github.com/novono/ESP32-P4-AirPlay/tree/e6a1a4c0b1278d634c52393fe00a89a4bc514893) with a local wrapper change to drain pending pictures. See components/s31_openh264/LICENSE.openh264 and third_party/decoder-notices.md. Other components retain their upstream licenses. ESP-IDF and managed dependencies are resolved separately by the build.
