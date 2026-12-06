# R55 — handheld gaming controls

R55 adds a **composite USB CDC + HID device** on the S3. The existing video CDC interface remains, and the HID interface exposes a generic Windows-compatible gamepad and keyboard. Windows uses its built-in HID driver. Steam Input can translate the generic gamepad into the Xbox layout for supported games; this is not native XInput/XUSB, and non-Steam XInput-only games may need a compatible input translation layer. No third-party driver or spoofed Xbox USB identity is used.

## Install

Pull main, rebuild the Windows EXE, and rebuild the S3 firmware with the new HID option. Existing IDF sdkconfig may contain HID_COUNT=0: in ESP-IDF PowerShell, back up sdkconfig if you customized it, then run `idf.py set-target esp32s3` to regenerate from the current defaults before flashing. Check sdkconfig includes CONFIG_TINYUSB_HID_COUNT=1. Use the actual flash COM port. The USB device may re-enumerate under a new COM number; select the streaming CDC port in the GUI. Build and install Silly Screens R55 on the handheld (new title ID). The CRT receiver stays unchanged.

Check **3DS gamepad / keyboard** before Start, and approve the local permission prompt. Input is disabled by default and granted only for the active USB session. Stop, USB disconnect, TCP disconnect or 250 ms report timeout neutralizes held controls. The AP is open; only enable input in a trusted environment. The HID device enumerates at USB connection, but no input is injected until the session is explicitly enabled.

## Old 3DS / 2DS layout

| Physical input | Xbox position |
|---|---|
| Circle Pad | Left stick |
| Touch right-stick area | Right stick, returns to center on release |
| B / A / Y / X | A / B / X / Y (physical positions) |
| D-pad | D-pad |
| L / R | LB / RB |
| Select / Start | Back / Start |
| LT / RT touch toggles | Left / right trigger |
| L3 / R3 touch toggles | Stick clicks |

The touch buttons are latching, so the original 3DS can use the right stick while a trigger is held. Touch them again to release; switching tabs releases all controls. Original hardware has no separate physical right stick, analog triggers or stick-click switches. New 3DS ZL/ZR are also mapped to triggers. The current right stick implementation is touch based on all models.

The bottom screen has MENU, PAD, KEYS, MOUSE tabs. PAD reserves every physical button for the game. MENU has stream mode, reconnect, audio, pause and exit controls. KEYS provides a touch QWERTY keyboard, number row, modifiers, space, Enter, Backspace, Escape and Tab. Modifier taps toggle; a touch key releases when lifted. MOUSE retains Circle Pad and L/R click mode (enable the GUI mouse checkbox too).

## Steam

Open Steam Settings > Controller, enable Steam Input for generic controllers as appropriate. In Windows run joy.cpl to verify the Silly Screens HID gamepad, axes and buttons. In the Steam controller configuration map the reported axes and buttons to the Xbox positions in the table. Per-game Steam Input may be required. The controller works independently of game detection; Steam controls game-specific binding. No automatic XInput-only compatibility is claimed.

## Status

R55 source and host regression are development changes until the Windows build, native ESP-IDF build, devkitARM build, and actual USB enumeration/Steam input are verified. The native virtual display driver remains a separate unfinished task.
