# Silly Screens over USB — R53 ESP-IDF migration candidate

Native ESP-IDF 5.3.1 ESP32-S3 N16R8 bridge (16 MiB QSPI flash, 8 MiB octal PSRAM, 80 MHz PSRAM). The previous Arduino sketch remains in `S3_USB_Bridge` as a baseline and shared protocol source. The CRT receiver and wire formats are unchanged. The native project uses native TinyUSB CDC, a 256 KiB PSRAM ingress ring with endpoint backpressure, a 256 KiB CRT forwarding queue, native Wi-Fi/esp-netif, NVS, lwIP and the original three-slot JPEG mailbox. UART logs are separate from the binary CDC stream. Firmware startup stops if N16R8 PSRAM is not detected rather than silently falling back. **Candidate: ESP-IDF target compilation and physical testing are not yet verified.**

## Build S3

Open an ESP-IDF 5.3.1 terminal in `S3_IDF`:

```sh
idf.py set-target esp32s3
idf.py build
idf.py -p YOUR_BOOTLOADER_COM_PORT flash
```

Use the actual bootloader COM port (the application USB port can change). No erase-flash step is required. A native UART monitor can show boot logs; the native USB port is for the Windows streaming application, not the console. Confirm 8 MiB physical PSRAM and approximately 8 MiB registered PSRAM at startup. The `PSRAM` diagnostic in the streamer reports allocator capacity, not the full raw chip size.

## 3DS

Build with devkitPro MSYS2 from `BrickCRT-3DS`: `make clean && make`. Install the new CIA named **Silly Screens R53** (distinct title ID). The bottom screen must say `SILLY SCREENS R53 / PUSH`; R49 uses legacy requests and cannot decode the rotated JPEGs. Run the Windows launcher `Windows/Start-3DS-Only.cmd`. Check actual FPS, stream-start count, TCP, receive, decode and render timings. 60 FPS is a target, not a measured result.

## Repository

Remote: https://github.com/sethfrnz33-droid/Silly-Screens-over-USB. To upload this complete tree, run `Publish-to-GitHub.cmd` once from the extracted folder with Git for Windows installed and signed in. It clones the existing repository, overlays this source tree, commits, and pushes without force. The GitHub checkpoint README already exists; this full tree supersedes it.
