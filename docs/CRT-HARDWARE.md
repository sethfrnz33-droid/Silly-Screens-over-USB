# CRT receiver hardware notes

The classic ESP32 receiver is optional. No CRT hardware is needed for the Nintendo 3DS setup. These notes document the **firmware-side logical signals** for the existing iMac G3 CRT interface, not a complete conversion schematic.

## Safety and scope

CRT assemblies can retain lethal voltages after power is removed. The repository does not contain a verified connector pinout, interface schematic, power-supply design, signal voltage specifications or a compatibility matrix covering iMac G3 revisions. Do not infer a direct ESP32-to-CRT connection from a signal name. Internal CRT work must be performed by a qualified technician; do not open or probe an energized assembly. An existing known-good low-voltage interface is required for the software procedure below. Power the receiver using its own board manufacturer's supported supply arrangement.

## Firmware-side signal assignments

The following are defined in [CRT_Receiver_PWM64.ino](../CRT_Receiver_PWM64/CRT_Receiver_PWM64.ino). They are ESP32 GPIO numbers, **not CRT connector pin numbers or instructions to wire them directly to a CRT**.

| Logical signal | Classic ESP32 GPIO |
|---|---:|
| Red PWM output | 25 |
| Green PWM output | 23 |
| Blue PWM output | 26 |
| Horizontal sync | 19 |
| Vertical sync | 18 |
| IVAD I²C SDA | 21 |
| IVAD I²C SCL | 22 |

The receiver source uses I²C at 10 kHz, IVAD address 0x46 and EEPROM address 0x53. The necessary level translation, grounding, termination, isolation and CRT-side connector mapping are not specified by the repository. Do not connect on the basis of these values alone.

## Software behavior

- Classic ESP32 with FabGL; Arduino ESP32 core 2.0.17 or earlier per upstream FabGL compatibility guidance. The exact original FabGL release is not recorded.
- Local network: open BrickCRT-R18, static IPv4 192.168.83.2/24, gateway 192.168.83.1, TCP 4777.
- Raster allocation: attempts 256×384 logical pixels with DoubleScan; falls back to 256×192 with QuadScan if RAM is insufficient. The firmware uses three PWM samples per logical pixel. Actual receiver capability is negotiated with the PC.
- Receiver serial monitor: 921600 baud. Startup logs report RAM, scanout, IVAD and TCP readiness.
- Serial commands: X/x and Y/y adjust existing geometry, S saves geometry, D restores defaults, J reconnects radio, I reports status. These are receiver firmware controls, separate from the Windows GUI zoom and pan.

Follow the [installation README](../README.md) for compilation and flashing. For an existing working R44 receiver using the matching open AP configuration, there is no need to reflash simply because the main S3 bridge has moved to ESP-IDF.

A complete physical wiring guide requires the exact validated CRT model, connector pinout, electrical interface schematic and verified power/ground arrangement from the hardware developer. These have not been supplied; no physical connection procedure is asserted here.
