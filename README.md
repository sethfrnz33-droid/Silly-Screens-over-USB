# Silly Screens over USB

BrickCRT: Windows desktop capture over native USB to an ESP32-S3 Wi-Fi access point, with an iMac CRT receiver and a Nintendo 3DS full-colour viewer.

## R52 checkpoint (2026-12-05)

- Windows streamer and CRT receiver currently use the BrickCRT R52 protocol, compatible with CRT R41/R42/R44.
- 3DS: 400 × 240 full-colour output; R52 transmits rotated 240 × 400 JPEGs for native framebuffer decoding and supports a continuous TCP window. The corresponding R52 client is required.
- Open local AP `BrickCRT-R18`, gateway and DNS `192.168.83.1`, CRT static IP `192.168.83.2`, DHCP pool `.100`–`.120`, CRT TCP 4777, 3DS TCP 4778.
- Hardware report: ESP32-S3 N16R8 (16 MB flash, 8 MB octal PSRAM, pending confirmation of exact module marking). R52 reported QSPI configured, PSRAM 0/0 KiB. Native ESP-IDF migration is the next development step.
- Current hardware log: legacy requests, zero displays, 152 JPEG decode failures. Verify correct CIA version before judging the new continuous-stream implementation. 60 FPS is a target, not a measured result.

## Repository status

This initial commit records the development checkpoint; it does not yet contain the full source tree or a verified ESP-IDF build. Do not treat it as a firmware release.
