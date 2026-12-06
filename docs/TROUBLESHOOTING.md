# Troubleshooting Silly Screens

Use the current [installation README](../README.md). Change one variable at a time; start in 3DS-only or CRT-only mode to isolate shared bandwidth issues.

## A. Git and tools

| Symptom | Action |
|---|---|
| git not recognized | Install Git for Windows, close/reopen the shell and run git --version. |
| destination path already exists | Use the existing clone and git pull --ff-only. Do not clone into it again. |
| Git asks for author identity | Installation does not require a commit. Use pull, not add/commit/push. |
| git pull refuses due to local changes | Run git status and preserve your modifications before merging. Do not force-reset a checkout containing your work. |
| PowerShell Set-Location path error | Confirm the checkout exists under Downloads and has S3_IDF, Windows and BrickCRT-3DS folders. Use Set-Location, not cmd.exe's cd /d. |
| PowerShell pastes multiline commands in reverse | Press Ctrl+C and paste the commands one line at a time. |
| idf.py not recognized | Open the ESP-IDF 5.3.1 PowerShell shortcut, not normal PowerShell. |
| CMake tries linking kernel32/user32 instead of ESP32 firmware | Check Get-Location. You are likely in the ESP-IDF framework directory or another non-project folder. Change to S3_IDF; confirm its CMakeLists.txt before building. Do not reinstall the compiler based on this error alone. |
| ESP-IDF misleading-indentation errors in bridge.cpp | Pull the latest main branch; the original three R53 compilation errors were fixed in commit 002a8db. |
| S3 fails with missing tusb.h in Arduino IDE | Wrong build path: build S3_IDF with ESP-IDF 5.3.1, not the old Arduino S3 sketch. |
| PWM64.h missing in Arduino IDE | Open the CRT sketch in its complete cloned folder, not a copied standalone .ino. |
| FabGL API errors | Verify the classic ESP32 board, Arduino ESP32 2.0.17 and FabGL version. Keep working CRT library versions rather than upgrading indiscriminately. |

## B. S3 flashing and USB

- Check that the S3 is the specified N16R8 board. The bootloader COM port, UART adapter port and native streaming CDC port are not necessarily the same. The example COM7 in the README is not a fixed assignment.
- Use a known-good USB data cable; try a direct PC USB connection instead of a hub if enumeration is unreliable.
- Close the GUI, serial monitor and other COM clients before flashing. If necessary use the board's documented bootloader procedure.
- When flashing succeeds, boot normally and refresh the GUI's port list. Select the native USB streaming port, not the debug UART.
- A firmware flash does not automatically install a new CIA; the handheld is a separately updated component.
- For no PSRAM / fatal boot error, use the UART log to confirm physical flash/PSRAM size, and check that the loaded configuration uses 16 MB flash and octal PSRAM. Do not bypass the memory guard or use the older QSPI settings. If switching board type or using an old local sdkconfig, review or regenerate that config before retrying.
- If a serial monitor is attached to the native streaming CDC port, close it. Boot console output is on UART. Binary CDC data is not a text log.

## C. Windows GUI

| Symptom | Action |
|---|---|
| SillyScreens.exe missing | Run Build-SillyScreens.ps1 once in the project's Windows folder. It creates the EXE locally. |
| .NET Framework compiler missing | Install/enable a supported .NET Framework 4.x installation for your Windows version; the builder checks Framework64 and Framework directories. |
| Engine compile/self-test fails | Pull main and rerun the builder. Inspect %TEMP%\SillyScreens-self-test-error.txt if it exists. |
| Engine format or interface changed | Close the app and rebuild the EXE using the current checkout. |
| App cannot find Start-Stream.ps1 | Restore EXE beside Start-Stream.ps1 in the Windows folder. Make a shortcut instead of moving the file. |
| Access denied / USB port unavailable | Close other streaming instances, terminal launchers or serial monitors that own the COM port. |
| No unique detected USB port | Choose the actual S3 streaming port manually, then click Start. Refresh after USB re-enumeration. |
| No secondary display listed | Use Windows Settings > System > Display to verify that a real or separately installed virtual display exists and is extended. Silly Screens does not install a virtual display. |
| No picture on either display | Confirm the correct source monitor, mode, matching S3 build and USB connection; copy the diagnostics log before rebooting. |

## D. 3DS build and connection

- If make is not found or DEVKITARM is missing, open devkitPro's own MSYS2 shell and confirm the 3DS development packages are installed.
- If jpeglib.h or -ljpeg is missing, install 3ds-libjpeg-turbo in devkitPro.
- If the 3DSX is built but CIA packaging fails because makerom or bannertool is missing, extract the executable from its release archive into a directory on PATH. Run command -v makerom and command -v bannertool before repeating make. The 3DSX build itself can still be valid.
- If you cannot install a CIA, confirm custom firmware/FBI are installed correctly using the console-specific 3ds.hacks.guide instructions.
- If the 3DS does not associate, enable wireless, delete any stale password-protected BrickCRT-R18 connection, create the open profile, and use automatic IP/DNS. Ensure the S3 AP is visible. The AP permits only two stations total; disconnect unrelated clients.
- If DHCP fails, consult the network table in README and try the documented static .3 address for one handheld. Never use .2, which belongs to the CRT.
- If Wi-Fi is connected but the screen is black, verify the HOME Menu application is Silly Screens R53 and its bottom screen says SILLY SCREENS R53 / PUSH. An older BrickCRT app is not the same executable. Press A to reconnect; ensure the PC GUI is started in a 3DS-enabled mode.
- A successful internet connection test is not required for local video; this network is not an internet router.

### Read the diagnostics in order

| Stage | Healthy indication | If it fails |
|---|---|---|
| USB control | S3 replies to settings/open handshake; telemetry appears | Check correct streaming COM port, flash version, other programs using port, S3 UART boot log. |
| Wi-Fi | Appropriate AP station count, assigned 3DS IP | Check 3DS wireless settings; station count alone includes the CRT. |
| TCP | 3DS TCP CONNECTED, peer IP | Open correct CIA, verify mode and address/port, press A to reconnect. |
| Stream start | Stream starts/legacy requests increases once when a push-mode connection opens | Repeated per-frame requests and absent timing indicate an older client or mode mismatch; confirm app title. |
| PC capture | Capture attempts increase | Confirm source monitor, output selection and GUI started. |
| USB JPEG | Received and upload ACK counters increase | Check credit, pending upload age, USB queue and encoder size. |
| Published | Frames reach S3 mailbox | A missing publication can mean a disconnected client or a replaced frame; compare TCP state and counter deltas. |
| TCP sent | S3 sends complete JPEG payload | Check link failure, Wi-Fi and client receive state. |
| Displayed | Displayed count and displayed FPS increase | Check bottom-screen decode/receive errors and matching client. TCP sent alone is not proof of display. |
| Decode errors | Ideally zero | Confirm R53 client, especially if all JPEGs fail. Inspect log and report actual error before replacing hardware. |

Counters are generally cumulative for the S3 session/boot, and capture attempts are not display FPS. A latest-frame mailbox intentionally allows unsent frames to be superseded. In continuous mode stream starts is not supposed to increase once per frame. The GUI retains the full detailed log behind its compact status labels.

## E. Low FPS, freezes and lockups

Test each output separately first. Record displayed FPS, PC uploads, JPEG size, S3 TCP write time, 3DS receive/body/decode/render time, USB pending age, queue peak, PSRAM and internal heap. A 60 FPS target requires an average 16.7 ms frame period at the display; the pipeline is overlapped, so one isolated measurement alone does not establish the bottleneck.

Start at JPEG quality 65 and 3000 kbps in handheld-only mode. Try a 30 FPS target or reduce the bandwidth/quality target for complex content; increase settings only while measuring actual displayed FPS. In dual mode, try a 2000 kbps 3DS budget and a lower CRT FPS cap. These are troubleshooting starting points, not guarantees. Stop before changing these launch settings.

If both video and control telemetry stop, copy the log before power-cycling. The issue can be USB/firmware/session handling rather than just the handheld decoder. The GUI has a reconnection path, but an unrecoverable firmware stall may still require a board reset. A growing decode failure count with normal USB counters is a different symptom from a frozen USB path.

## F. CRT-only issues

Read [CRT hardware notes](CRT-HARDWARE.md). Use the receiver UART at 921600 baud. Expect successful video allocation, IVAD READY, static IP 192.168.83.2 and TCP ready on 4777. An old R44 receiver using a secured AP profile must be updated to the open-network configuration in this repository. No changes to CRT timing, electrical wiring or interface hardware are required for normal S3 software updates. Do not troubleshoot an energized open CRT.

## G. What to include in a bug report

1. Output of git log -1 --oneline.
2. Exact module markings, flash/PSRAM specifications, which USB connector is used, ESP-IDF version; for CRT include Arduino ESP32/FabGL versions and receiver board.
3. Output mode, source resolution, target FPS, quality and bandwidth.
4. Full GUI Copy log output, including startup and the period before the failure.
5. 3DS bottom-screen app title, IP, error and frame counters, if applicable.
6. S3 UART boot log (physical PSRAM, allocator size, reset reason), and CRT receiver UART log if relevant.
7. Whether the issue is reproducible in one-output mode and whether restarting the GUI alone recovers it.

Remove private screen contents, unrelated network details and any credentials before posting a public issue.
