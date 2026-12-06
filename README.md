# Silly Screens over USB

Stream a Windows desktop over USB to an ESP32-S3, then wirelessly to a Nintendo 3DS, a modified iMac G3 CRT, or both. The PC application is a normal graphical Windows executable: no terminal is required while streaming.

**Current baseline: R53 native ESP-IDF bridge + SillyScreens Windows GUI + R53 3DS application + R44 CRT receiver.** Follow this README for installation. Older R-series instructions are historical and must not be mixed with this setup.

## Live Nintendo 3DS demo

| 3DS streaming demo — reported 18 FPS | Additional hardware demo |
| --- | --- |
| ![First looping demo](docs/media/silly-screens-3ds-demo.gif) | ![Second looping demo](docs/media/silly-screens-demo-2.gif) |

[**Watch the 3DS streaming demo (MP4)**](https://github.com/sethfrnz33-droid/Silly-Screens-over-USB/blob/main/docs/media/silly-screens-3ds-demo.mp4?raw=true)

Real hardware playback of *The Suite Life of Zack & Cody* on the 3DS: **18 FPS average, reported by the project owner**. The silent looping preview plays directly in this README; the linked MP4 retains the recording audio if present. The clip is a short demonstration of the working streaming setup, not a standardized benchmark. The application targets up to 60 FPS; actual displayed FPS depends on the hardware, image content and shared transport. The demo is a web-compressed copy of the owner-supplied recording.

## R55 handheld controller update

See [R55 controller setup](docs/R55-CONTROLS.md) for the native USB HID gamepad, touchscreen right stick and touch keyboard. R55 requires matching S3 firmware and CIA. The CRT receiver remains unchanged.

## R54 gaming update

See [R54 latency and resolution guide](docs/R54-LATENCY.md) for the new gaming mode, lower handheld render resolutions, and Windows display-mode controls. R54 is a development update; flash the S3 and install matching CIA before selecting GAME or a reduced resolution. The R53 baseline installation procedure below still applies, substituting R54 for the current handheld title.

## 1. Choose your setup

| What you want | Hardware required | Software you need |
|---|---|---|
| Nintendo 3DS only | Windows PC, ESP32-S3 N16R8, USB data cable, 3DS with custom firmware | Git, ESP-IDF 5.3.1, devkitPro for the initial CIA build, Windows GUI |
| CRT only | Windows PC, ESP32-S3 N16R8, USB data cable, separately powered classic ESP32 receiver and an already correctly interfaced CRT | Git, ESP-IDF 5.3.1, Arduino IDE and FabGL for CRT firmware, Windows GUI |
| Both displays | All of the above | All of the above |

**The ESP32-S3 is required in every setup.** The CRT receiver is not required for 3DS-only streaming. devkitPro is only needed to build or update the 3DS app. Arduino IDE is only needed for the CRT receiver; do not use it to build the R53 S3 bridge.

The Windows computer supplies the image. The S3 creates its own local Wi-Fi access point; the PC stays connected by USB and does not have to join that access point.

## 2. Download the project with Git (once)

1. Install [Git for Windows](https://git-scm.com/download/win). Use the default option that makes Git available from Windows command-line programs.
2. Open **Windows PowerShell** from the Start menu, not Git Bash or devkitPro MSYS2.
3. Paste each command below separately and press Enter. The guide uses your Windows user's Downloads folder; no hardcoded username is required.

```powershell
git --version
Set-Location "$HOME\Downloads" -ErrorAction Stop
git clone https://github.com/sethfrnz33-droid/Silly-Screens-over-USB.git
Set-Location "$HOME\Downloads\Silly-Screens-over-USB" -ErrorAction Stop
git status
```

If the folder already exists because you previously cloned the project, skip the clone command and use:

```powershell
Set-Location "$HOME\Downloads\Silly-Screens-over-USB" -ErrorAction Stop
git pull --ff-only
```

Your project now lives at C:\Users\<your-user>\Downloads\Silly-Screens-over-USB. Keep this folder for future updates. You do **not** need to create a GitHub account, configure a commit identity, push files, download a ZIP or run the historical publishing script simply to install or update the public project.

## 3. Build and flash the main ESP32-S3 bridge

### 3.1 Required hardware

The supplied native firmware is configured for **ESP32-S3 N16R8** (16 MiB flash, 8 MiB octal PSRAM). Check the module marking or board manufacturer's specification before proceeding. This configuration is not intended for N4R2, N8R2, non-PSRAM modules or boards with quad PSRAM. It deliberately stops startup if the required external RAM is missing.

Connect the board with a USB **data** cable. If your board has two USB connectors, the native USB/OTG connector is the one used for streaming; a separate USB-to-UART connector may be used to flash and monitor boot messages. Consult your particular board's labels/manual. Native USB uses the S3's USB D-/D+ GPIO19/GPIO20; development boards normally route these internally. Do not connect the CRT receiver to those USB pins.

### 3.2 Install the ESP-IDF toolchain (once)

1. Follow [Espressif's ESP-IDF 5.3.1 Windows installation guide](https://docs.espressif.com/projects/esp-idf/en/v5.3.1/esp32s3/get-started/windows-setup.html). Choose the Windows installer and select **v5.3.1**, including the ESP32-S3 tools.
2. When installation is complete, launch the **ESP-IDF 5.3.1 PowerShell** shortcut from the Start menu.
3. Confirm that the environment is active:

```powershell
idf.py --version
git --version
```

Use the provided ESP-IDF PowerShell rather than an ordinary PowerShell for all firmware build commands. The project dependency manifest requires IDF >=5.3.1 and <5.4 and pins esp_tinyusb 1.4.4. The first build downloads managed components, so internet access on the PC is needed during setup.

### 3.3 Compile

In the ESP-IDF PowerShell, paste these commands one at a time:

```powershell
Set-Location "$HOME\Downloads\Silly-Screens-over-USB\S3_IDF" -ErrorAction Stop
Get-Item .\CMakeLists.txt
idf.py set-target esp32s3
idf.py build
```

Expected: build completes without compiler errors. If the directory is wrong, stop and correct it before running idf.py. Do not build in C:\Espressif\frameworks\esp-idf-v5.3.1 itself.

The configuration is already supplied in S3_IDF/sdkconfig.defaults:

| Setting | Value |
|---|---|
| Target | ESP32-S3 |
| Flash | 16 MiB, DIO, 80 MHz |
| PSRAM | Octal, 80 MHz, initialized at boot |
| CPU | 240 MHz |
| USB | Native TinyUSB CDC |
| Console | UART (separate from streaming CDC) |
| Video memory | 256 KiB USB ingress ring, 256 KiB CRT queue, three JPEG slots in PSRAM |

You do not have to set these again in an Arduino menu. Do not change the memory type to QSPI PSRAM for this module.

### 3.4 Flash

1. Close the Windows GUI, Arduino serial monitor and any other program using the board's COM port.
2. Open Windows Device Manager > Ports (COM & LPT), unplug and reconnect the board to identify its port. In PowerShell you can also list ports:

```powershell
[System.IO.Ports.SerialPort]::GetPortNames()
```

3. Flash using the actual **bootloader/flashing port**. COM7 is only an example, not a universal assignment.

```powershell
idf.py -p COM7 flash
```

4. If flashing cannot connect, use the board's documented BOOT/RESET procedure to enter download mode, check the port again and retry. On a typical BOOT/EN-equipped S3 board, hold BOOT, tap EN/RESET, then release BOOT.
5. After a successful flash, let the board restart normally (tap RESET without holding BOOT if needed). The streaming USB port may appear under a different COM number.

Do not routinely erase all flash: that deletes saved settings. If you want boot logs, use the UART console connection and its COM port, for example idf.py -p COM7 monitor. Exit the monitor with Ctrl+]. The **native streaming CDC port is a binary transport**, not a text console; do not attach a serial monitor to it while streaming.

### 3.5 Verify the bridge

On the UART boot console, the R53 banner reports IDF version, flash size, physical PSRAM and allocator capacity. For N16R8 the flash should be 16,777,216 bytes and physical PSRAM 8,388,608 bytes. Free/registered heap can be smaller than physical capacity. Look for successful USB ingress initialization and the local AP startup message. If PSRAM is missing, resolve the hardware/configuration problem first; the R53 firmware intentionally refuses to stream without it.

You should see the **BrickCRT-R18** Wi-Fi network from a nearby device. Do not change its name or security settings independently on either board.

## 4. Install the Windows graphical application

Use normal **Windows PowerShell** (ESP-IDF is not required for this step).

```powershell
Set-Location "$HOME\Downloads\Silly-Screens-over-USB\Windows" -ErrorAction Stop
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Build-SillyScreens.ps1
```

The builder uses the installed Windows .NET Framework 4.x C# compiler, compiles the WinForms application and runs an engine self-test. It does not require Visual Studio, MSYS2 or an Arduino installation. The execution-policy option is limited to this child PowerShell process; it does not alter the machine-wide setting.

Expected: Built and tested ...\Windows\SillyScreens.exe.

Open File Explorer, browse to the project's Windows folder and double-click **SillyScreens.exe**. Alternatively, the following command opens it immediately:

```powershell
Start-Process .\SillyScreens.exe
```

You can create a desktop shortcut to the EXE. Keep the original EXE in the Windows folder beside Start-Stream.ps1: it loads that repository's streaming engine in-process. Copying the EXE alone to another folder will not work. No PowerShell streaming window is launched.

Optional: [Windows GUI build artifacts on GitHub Actions](https://github.com/sethfrnz33-droid/Silly-Screens-over-USB/actions/workflows/windows-app.yml). A successful run may have an EXE artifact, subject to GitHub's retention and download requirements; it still needs the matching checkout. The local build above is the primary reproducible installation method.

## 5. Nintendo 3DS installation (skip for CRT-only)

### 5.1 Prepare the console

The console must already support homebrew with custom firmware and have FBI installed to use CIA packages. Follow [3ds.hacks.guide](https://3ds.hacks.guide/) for your exact console model and system version if not yet prepared. Silly Screens does not install custom firmware itself.

### 5.2 Install the PC build tools (once)

1. Install [devkitPro](https://devkitpro.org/wiki/Getting_Started) for Windows, including the 3DS development tools.
2. Open **devkitPro MSYS2** from its own Start menu shortcut. Do not use ordinary Git Bash, generic UCRT64 MSYS2 or ESP-IDF PowerShell for this section.
3. Install the dependencies:

```bash
pacman -S --needed 3ds-dev 3ds-libjpeg-turbo
```

4. For a CIA, download Windows builds of [makerom](https://github.com/3DSGuy/Project_CTR/releases) and [bannertool](https://github.com/Epicpkmn11/bannertool/releases). Extract their actual executable files (not just the ZIP archives) into devkitPro's tools/bin folder, keeping any required accompanying runtime files. Alternatively place the executables in a dedicated folder on PATH.

Verify the directory and tools inside the devkitPro shell:

```bash
printf 'DEVKITPRO=%s\nDEVKITARM=%s\n' "$DEVKITPRO" "$DEVKITARM"
export PATH="$DEVKITPRO/tools/bin:$PATH"
command -v makerom
command -v bannertool
```

Both command -v calls must print paths. If one is missing, correct its installation before building the CIA. A standard Windows installation often uses C:\devkitPro\tools\bin, but the environment variables are the authoritative paths.

### 5.3 Build the application

Still in **devkitPro MSYS2**:

```bash
cd "$(cygpath -u "$USERPROFILE")/Downloads/Silly-Screens-over-USB/BrickCRT-3DS" && make clean && make
```

If USERPROFILE is not available, navigate to your actual checkout using /c/Users/your-user/Downloads/... instead.

A successful build creates:

- BrickCRT-3DS.cia — installable HOME Menu application.
- BrickCRT-3DS.3dsx — Homebrew Launcher executable.

If you only need a 3DSX, use make 3dsx; it does not need the CIA packaging tools. To package a previously built 3DSX/ELF into a CIA, use bash build-cia.sh (it ensures build outputs exist).

### 5.4 Install the CIA

1. Power off the 3DS before removing its SD card.
2. Copy BrickCRT-3DS.cia from the project's BrickCRT-3DS folder to an easy-to-find folder on the SD card, such as cias.
3. Eject the SD card safely, return it to the 3DS and power on.
4. Open FBI, select SD, browse to cias, select BrickCRT-3DS.cia and choose Install CIA. Return to HOME Menu and unwrap the new app if prompted.
5. Launch **Silly Screens R53**. The bottom screen must read **SILLY SCREENS R53 / PUSH**. Do not launch the older BrickCRT R49/R51 application by mistake. R53 deliberately uses a different title identifier (UniqueId 0xFBC53); older installs may still be present.

For the 3DSX alternative, copy BrickCRT-3DS.3dsx into the SD card's 3ds folder and launch it from Homebrew Launcher.

### 5.5 Connect the 3DS to the S3 network

With the S3 powered and its AP running:

1. On 3DS: System Settings > Internet Settings > Connection Settings.
2. Create a new connection (or delete/recreate an old BrickCRT-R18 profile with a saved password).
3. Search for access points, select **BrickCRT-R18**, choose no security/password.
4. Use automatic IP and DNS, no proxy. Save the connection. Keep wireless enabled and ensure the console is using this connection, not a different saved network.
5. Return to HOME Menu and open Silly Screens R53.

| Network setting | Value |
|---|---|
| SSID | BrickCRT-R18 |
| Security | Open, no password |
| Access point / gateway | 192.168.83.1 |
| Subnet mask | 255.255.255.0 |
| DHCP pool | 192.168.83.100–192.168.83.120 |
| Primary DNS | 192.168.83.1 |
| 3DS video destination | 192.168.83.1 TCP port 4778 |
| CRT static address | 192.168.83.2 TCP port 4777 |

The S3 serves DHCP, local DNS and a local connectivity-check response. It is not an internet router; the system connection test may still fail depending on console behavior. Automatic configuration is preferred. If DHCP fails, a single 3DS can use a manually assigned 192.168.83.3 address, subnet 255.255.255.0, gateway and primary DNS 192.168.83.1. Do not assign .2 to the 3DS. No PC internet sharing is required.

**The network is intentionally unencrypted.** Anyone within range can potentially connect or observe screen contents. Use it in a controlled environment and avoid displaying confidential information. The firmware allows two associated stations total.

## 6. CRT ESP32 receiver (skip for 3DS-only)

This is a separate **original/classic ESP32** running the R44 FabGL-based receiver, not the ESP32-S3 USB bridge. A working R44 receiver with the open-network configuration can stay installed.

> **CRT hardware safety:** This project contains firmware and logical ESP32 pin assignments, not a verified electrical schematic for every iMac G3 model. CRTs contain potentially lethal high voltage and stored energy, even after unplugging. Do not open, modify, probe or connect to an energized CRT, and do not infer CRT connector pins, signal amplitudes or grounding from the GPIO numbers. Use only an already validated low-voltage video/control interface or have a qualified CRT technician build/verify it. This README is a software installation guide, not an internal CRT conversion procedure.

### 6.1 Install Arduino tools (once)

1. Install [Arduino IDE](https://www.arduino.cc/en/software).
2. In File > Preferences, add the Espressif Boards Manager URL if needed:
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
3. In Boards Manager, install **esp32 by Espressif Systems version 2.0.17**. FabGL's upstream project documents compatibility with 2.0.17 or earlier, not current Arduino ESP32 3.x.
4. In Library Manager, install **FabGL** by Fabrizio Di Vittorio. See the [upstream FabGL project](https://github.com/fdivitto/FabGL). The repository does not pin the exact previously used FabGL release; if you already have a working CRT toolchain, retain it. Record the library version if reporting an error.

### 6.2 Program the receiver

1. In Arduino IDE open CRT_Receiver_PWM64/CRT_Receiver_PWM64.ino directly from the cloned project. Keep PWM64.h, StreamProtocol.h, VideoModes.h and LinkConfig.h beside the sketch; do not copy only the .ino.
2. Select the exact classic ESP32 board in Tools > Board (ESP32 Dev Module for a compatible generic classic ESP32 board). Match flash size and optional PSRAM to that actual receiver board; do not reuse the N16R8 S3 settings.
3. Select the receiver's own COM port. Click Verify, then Upload.
4. Open its serial monitor at **921600 baud** for receiver diagnostics. The receiver will join the S3 AP using 192.168.83.2. Close the monitor when finished.

The firmware's logical signal mapping is documented separately in [CRT hardware notes](docs/CRT-HARDWARE.md). Receiver readiness requires successful scanout allocation and IVAD communication. Firmware tries the higher 256×384 raster first, with 256×192 fallback when memory is insufficient. Actual supported raster is negotiated with the Windows app.

Expected diagnostics: R44 PWM64 boot, IVAD READY, TCP ready, PWM64 streaming connected and CRC-valid first frame copied to scanout. If IVAD initialization is not ready, consult the hardware notes and your validated interface; do not keep reflashing the S3 to resolve a CRT electrical problem.

## 7. Start streaming

1. Power the S3, connect its native USB data port to the Windows PC, and close any serial monitor using that port.
2. If using a CRT, power the already validated CRT receiver/interface and allow it to join the network.
3. Open SillyScreens.exe.
4. Select the USB streaming COM port. The app tries to detect an Espressif USB candidate; if several ports appear, use Device Manager to identify the S3 native streaming port. It may differ from the port used for flashing. Click Refresh after changing cables or restarting the board.
5. Select the source monitor. For an existing extended display, select the secondary display by resolution and name; for desktop mirroring, choose the primary display. The app captures existing Windows displays; it does not create a virtual monitor or install a virtual-display driver.
6. Choose **3DS only**, **CRT only**, or **CRT + 3DS**.
7. Start with the settings below. Click Start, then launch the R53 app on the 3DS if using it. The handheld automatically reconnects; its bottom screen shows live connection and rendering information.

| Control | Starting value |
|---|---|
| CRT FPS | 31 |
| 3DS FPS | 60 (target, not guaranteed) |
| JPEG quality | 65 (adaptive maximum) |
| 3DS bandwidth budget | 3000 kbps for 3DS-only; try 2000 kbps in dual mode |
| Cursor | On if desired |
| Stretch | Off to preserve aspect ratio |

Test 3DS-only and CRT-only separately before combining them. Use Stop before changing the monitor, mode or capture settings, then Start again. Stop requests a graceful disconnect, so it can take a few seconds if an ACK is pending.

While streaming, use Zoom +/−, Left/Right/Up/Down, Reset, Gamma, Colour, Raster, Palette and Save. CRT gamma, colour quantization and raster controls affect the CRT, not 3DS JPEG quality. Save stores the display geometry/settings on the S3; the GUI also remembers its local selections.

3DS buttons: **A** reconnect; **B** pause/resume; **START** exit.

### What the displays actually receive

- 3DS: native 400×240 2D image, 24-bit decoded colour, lossy JPEG (the wire image is rotated 240×400 for framebuffer layout). No 800-column stereoscopic mode.
- CRT: PWM64 64-colour logical pixels, lossless block-delta transport, raster based on the receiver's available RAM.
- Both outputs share the same USB and Wi-Fi resources. The 60 FPS option is a capture target, not a promise of display throughput. At 60 FPS, even a 6,250-byte JPEG consumes 3 Mbit/s before overhead; complex scenes may require lower quality or frame rate. This version does not stream audio or send input back to Windows.

## 8. Future updates: Git pull, not ZIP files

Keep your existing clone. Close Silly Screens before pulling an update or flashing the S3.

In normal PowerShell:

```powershell
Set-Location "$HOME\Downloads\Silly-Screens-over-USB" -ErrorAction Stop
git pull --ff-only
git log -1 --oneline
```

Read the new revision's instructions. Only reflash/rebuild components that the revision requires:

| Component changed | What to do |
|---|---|
| S3 native firmware or shared protocol | Use ESP-IDF PowerShell, enter S3_IDF, build/flash using the actual flash COM port |
| Windows streaming engine only | Close and reopen SillyScreens.exe; it loads the updated engine |
| Windows GUI or engine interface | Run Windows/Build-SillyScreens.ps1 again and reopen EXE |
| 3DS app | Rebuild CIA with devkitPro and install the new matching app |
| CRT receiver | Reflash only the classic ESP32 using Arduino IDE |

For normal S3 updates, use this in the ESP-IDF PowerShell after pulling:

```powershell
Set-Location "$HOME\Downloads\Silly-Screens-over-USB\S3_IDF" -ErrorAction Stop
idf.py -p COM7 flash
```

Again, replace COM7 with the flash port. The flash action builds changed files automatically. Do not run set-target or fullclean on every update unless the revision requires a clean configuration. If a firmware update changes the configuration defaults, regenerate the configuration as instructed by that revision (preserve any deliberate local settings first).

The GUI can survive compatible engine changes without rebuilding, but it is not a guarantee that all future protocol or UI changes will be compatible. Keep the S3, engine and handheld protocol versions matched.

## 9. Troubleshooting

See the detailed [troubleshooting guide](docs/TROUBLESHOOTING.md) before changing settings or reflashing unrelated devices.

## 10. Project layout and verification

| Folder/file | Purpose |
|---|---|
| S3_IDF/ | Current native S3 firmware; build here using IDF |
| S3_USB_Bridge/ | Shared headers and historical Arduino S3 baseline; not the current S3 build target |
| Windows/ | GUI, one-time EXE builder and shared capture engine |
| BrickCRT-3DS/ | Handheld homebrew source and CIA build assets |
| CRT_Receiver_PWM64/ | R44 receiver sketch and required headers |
| tests/ | Host-side protocol, buffering, network and JPEG regressions |
| TEST_RESULTS.txt | Historical test records |

Windows GUI compilation and engine self-test passed in [GitHub Actions run 1](https://github.com/sethfrnz33-droid/Silly-Screens-over-USB/actions/runs/47593803638). The project owner also reported the native S3 build/flash and Windows GUI working on their hardware after the compiler fix. The latest full 3DS/CRT end-to-end performance, exact FabGL dependency version, and physical CRT connector/interface details are not independently verified. Do not interpret the host regression results as a hardware certification or a verified 60 FPS result.

The project intentionally retains historical source and test files for development reference. The installation instructions in this README supersede old release notes and the historical ZIP publishing workflow.
