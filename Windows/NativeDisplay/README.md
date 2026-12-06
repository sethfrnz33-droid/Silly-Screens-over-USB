# Silly Screens native Windows display (development)

This is our own Microsoft IddCx / UMDF display driver, adapted from the Microsoft Windows-driver-samples indirect-display sample (MS-PL license in Driver/LICENSE-MS-PL). It does not use any third-party virtual-monitor application. The Windows driver exposes a real additional display to Windows and publishes its composed D3D11 swap-chain surface through an administrator-only device interface. The Windows streaming engine consumes those frames directly; Native USB display mode refuses to fall back to GDI desktop capture.

## What is included

- One monitor with 800x480 (preferred), 1280x768, 640x480 and 1024x768 modes at 60 Hz.
- USB-specific PnP discovery: only the existing Silly Screens firmware product string and Espressif VID match; a normal ESP32 serial port alone is insufficient.
- Our Windows service enumerates the display as a child of the matching physical USB serial device, automatically after startup and USB attachment; removal follows unplugging. No separate GUI program needs to stay open to enumerate it. The service does not open the COM port or read/stream display pixels.
- The existing Windows GUI and streaming engine continue to manage the USB video connection, resolution, audio and controller permissions. CRT and 3DS protocol and firmware are unchanged relative to R57.
- Native mode uses the Windows display device name and direct driver frame interface. Multiple connected Silly Screens devices are not supported in native mode in this version.
- A signed-package installer and targeted rollback script are included.

## Development build (Windows 11 x64)

Run from a Visual Studio Developer PowerShell with MSBuild, C++ tools and NuGet.exe. The SDK and WDK versions are pinned in Driver/packages.config.

~~~powershell
.\Windows\Build-SillyScreens.ps1
.\Windows\NativeDisplay\Build-Driver.ps1
~~~

The driver package is under Windows/NativeDisplay/Package. The build produces an unsigned development package. **Do not install it until it has been appropriately signed and Windows accepts its catalog.** A production Microsoft-signed package is not supplied by this repository. See the [Microsoft driver signing documentation](https://learn.microsoft.com/windows-hardware/drivers/develop/signing-a-driver) for development and release requirements.

After obtaining a valid signed package, run the following from an Administrator PowerShell:

~~~powershell
.\Windows\NativeDisplay\Install-Driver.ps1
~~~

The installer stages the driver using PnPUtil, then installs our own USB monitor service into an administrator-controlled Program Files directory. It does not disable signature checks or change Secure Boot or test-signing settings. The service is automatic-start; its monitor is removed when the matching USB device disappears.

Open Windows Display Settings and choose Extend if Windows has not already extended the desktop. Launch the development SillyScreens.exe as administrator, select Native USB display, then Start. Select the desired resolution in Windows or the existing resolution dialog. Use Low latency for the 3DS; this changes the encoded raster, not the Windows desktop mode.

## Rollback

Close Silly Screens first, then run from Administrator PowerShell:

~~~powershell
.\Windows\NativeDisplay\Uninstall-Driver.ps1
~~~

This stops and deletes our service and removes only our matching display-driver packages. It does not remove the S3 CDC or HID drivers.

## Validation boundaries

The GUI self-test checks the direct frame header, supported dimensions, BGR ordering, stride and invalid/truncated frames. The Native Windows display GitHub Actions workflow builds both Windows components and the WDK driver. A successful build is not proof of hardware enumeration, signed installation, sleep/resume, frame delivery or improved measured latency. Those must be verified on the actual Windows 11/S3/3DS setup. The development interface currently requires administrator access to avoid exposing desktop pixels to other local users.
