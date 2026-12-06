# Silly Screens — 3DS Streaming Deck

Turn a Nintendo 3DS into a portable Windows streaming deck: a native USB-connected desktop, wireless low-latency video and audio, gamepad and keyboard input, a trackpad, and a drawing tablet. An optional independent bottom-screen display extends the Windows desktop again.

> Development release on `native-display-prototype`. The top-screen native display has been tested by the project owner on Windows 10 22H2. The new drawing and independent bottom-screen paths require physical testing.

## Hardware and connection

- Windows 10 22H2 or Windows 11 x64 PC.
- ESP32-S3 bridge with the project's native USB CDC/HID firmware; use its native USB connector.
- Nintendo 3DS with homebrew support (custom firmware for CIA installation) and DSP firmware for audio.
- Connect the 3DS to the S3's Wi-Fi AP (currently `BrickCRT-R18`); the video server uses `192.168.83.1:4778`.
- The PC communicates over USB; the handheld receives video and audio over the S3's local Wi-Fi.

## Windows application

Open `Windows/SillyScreens.exe` as administrator. Select the bridge USB port and **Native USB display**. The existing signed native top-screen driver and its USB monitor service are sufficient for normal streaming. The display appears in Windows Display Settings when the bridge connects; choose **Extend**, then set a 5:3 mode such as 800 × 480 or 1280 × 768.

Choose the render resolution, FPS cap, JPEG quality and bandwidth budget. Start with the **Low latency** preset (200 × 120, 60 FPS cap) or **Sharp gaming** (240 × 144). Actual displayed FPS depends on compression, network and handheld decoding. Enable the desired mouse/pen, gamepad/keyboard and audio input options before starting. The local AP is open; only enable remote input on a trusted network.

The EXE provides independently adjustable mouse X and Y sensitivity (10–400%) and master streamed volume (0–400%) while streaming. Settings persist locally. Handheld gain is adjustable separately to 800% with peak limiting; high gain can distort, so increase gradually. The master control applies only to streamed audio, not Windows system volume.

## Handheld controls

- **HOME:** connection diagnostics, game/video mode, reconnect, pause, audio and volume.
- **PAD:** gamepad with physical buttons and touch right stick.
- **KEYS:** keyboard with modifier keys.
- **MOUSE:** relative trackpad and circle-pad pointer; L and R are mouse buttons.
- **DRAW:** the bottom screen mirrors the top-screen stream with its aspect ratio preserved. Touch the image to left-click; drag while touching to draw; lift to release. Enable Mouse / pen input and Allow drawing in the EXE. The pen is mapped into the exact captured desktop, not the primary display or surrounding letterbox.
- **START + SELECT:** request independent bottom display on/off while streaming. Enable the shortcut in the EXE before starting. The combo is separate from the regular drawing mode and requires the optional bottom driver.

Game mode uses one in-flight video frame and a latest-frame mailbox. The deck prioritizes video uploads and uses adaptive JPEG quality. No measured latency improvement is claimed until hardware testing.

## Optional independent bottom display

The bottom-screen driver has a separate hardware ID, UMDF host group, monitor container and readback interface. It does not overwrite the signed top-screen package. The bottom display supports 320 × 240, 640 × 480, 800 × 600, 960 × 720 and 1024 × 768 at 60 Hz. Its native LCD is 320 × 240; the render setting scales the streamed top and bottom images together.

1. Download the unsigned **SillyScreens-unsigned-bottom-driver** ZIP from the [native display Actions run](https://github.com/sethfrnz33-droid/Silly-Screens-over-USB/actions/runs/47627824077/artifacts/15977459762) (GitHub login may be required).
2. Save the artifact ZIP in Downloads. With your existing trusted Silly Screens development signing certificate and SDK SignTool, run Administrator PowerShell:

```powershell
cd "$HOME\Downloads\Silly-Screens-over-USB"; powershell.exe -ExecutionPolicy Bypass -File .\Windows\NativeDisplay\Install-BottomDriver.ps1 -Package "$HOME\Downloads\SillyScreens-unsigned-bottom-driver.zip"
```

3. Enable **Independent bottom display** in the EXE, then extend the new display in Windows Display Settings if needed. Use **Bottom resolution** to change its Windows desktop mode independently.
4. Enable **Allow START+SELECT toggle** before starting to switch from the handheld. The app owns the optional monitor and removes it on disable, disconnect or close. The original top display stays connected. In independent mode, the lower screen shows the separate desktop instead of the touch controls; use the combo again to return to those controls.

The two desktops share the USB/Wi-Fi video budget and are encoded as separate sections of a single bounded JPEG. This is not a mirror; the source and resolution are independent. Dual mode is a development feature, not yet verified on physical hardware.

## Updating the working checkout

Close Silly Screens. Keep signed driver packages outside the repository. Run **Administrator PowerShell**:

```powershell
cd "$HOME\Downloads\Silly-Screens-over-USB"; Get-Process SillyScreens -ErrorAction SilentlyContinue | Stop-Process -Force; git stash push -u -m "Pre-Streaming Deck backup"; git pull --ff-only; if ($LASTEXITCODE -eq 0) { powershell.exe -ExecutionPolicy Bypass -File .\Windows\Build-SillyScreens.ps1 }
```

Rebuild and flash the S3 in ESP-IDF PowerShell:

```powershell
cd "$HOME\Downloads\Silly-Screens-over-USB\S3_IDF"; idf.py build; if ($LASTEXITCODE -eq 0) { idf.py flash monitor }
```

Rebuild the 3DS app in devkitPro MSYS2:

```bash
cd /c/Users/Seth/Downloads/Silly-Screens-over-USB/BrickCRT-3DS && make clean && make && bash build-cia.sh
```

Install the resulting CIA through FBI. The existing title and unique ID (0xFBC58) remain unchanged so the update replaces the installed app. No top-driver reinstallation or re-signing is required for the new streaming controls.

## Native driver development

See [NativeDisplay README](Windows/NativeDisplay/README.md) for the original driver setup and [Windows build workflow](.github/workflows/native-display.yml) for both driver packages. Windows 10 and Windows 11 use separate UMDF INF installation sections. Development signing is required for unsigned driver artifacts; no changes to Secure Boot or signature enforcement are made.

## Project status

The current Windows GUI self-test checks input mapping, sensitivity, audio gain and the native callback ABI. Host regression tests exercise JPEG decode and audio gain including dual frames. GitHub Actions builds Windows, ESP32-S3 and Nintendo 3DS targets. Compilation and regression checks do not substitute for physical streaming, drawing, audio or display enumeration tests.
