# R54 gaming latency and resolution

**Candidate, not yet hardware benchmarked.** The CRT wire protocol, timing and receiver remain unchanged.

Update the Git checkout, flash S3_IDF and rebuild/install the R54 CIA; rebuild the Windows EXE using Build-SillyScreens.ps1. The 3DS HOME Menu title is Silly Screens R54 (new ID). The R54 app defaults to GAME, press X to reconnect in VIDEO mode or back to GAME. Use VIDEO with older R53 S3 firmware; GAME needs R54 S3 firmware. R53 clients continue using P (three-frame throughput window). L selects one unacknowledged display frame. On three-slot PSRAM builds, USB credit is replenished upon publication so the waiting frame is replaced by the newest one, rather than queuing every frame. On two-slot fallback, the original credit logic remains.

Windows GUI: 3DS render selector 400x240 (native), 320x192, 200x120 (fastest candidate). Lower modes require R54 client, which scales to the 400x240 LCD. Start at 200x120 for latency measurements, compare native resolution and VIDEO mode. The Resolution button uses Windows' own mode enumeration for an existing selected display, tests the mode and reverts after 15 seconds if not confirmed. Stop before adjusting resolution. USB/display changes refresh the selectors while idle.

One-frame window can lower queue delay at the expense of throughput. At the reported 18 FPS, two extra queued frames could account for approximately 111 ms, but no glass-to-glass latency has been measured. The 3DS LCD still requires its refresh cycle and JPEG decoding. Measure a high-speed recording of a frame counter visible on both source and receiver; existing decode/receive/display timings are not end-to-end measurements.

## Native Windows virtual display (not implemented yet)

A genuine additional monitor requires a Windows Indirect Display Driver (IddCx/UMDF), not a CDC descriptor or a screen detection trick. See Microsoft's [IDD overview](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/indirect-display-driver-model-overview) and [sample](https://learn.microsoft.com/en-us/samples/microsoft/windows-driver-samples/indirect-display-driver-sample/). The intended release is a single Silly Screens installer bundling a properly signed driver, with automatic USB-arrival/removal handling, modes including 400x240/800x480/640x480/1280x720 and monitor creation/removal, followed by native swap-chain capture. The driver needs a Windows WDK build, signed package, installation and physical validation. No unsigned third-party driver or security bypass is included. The current GUI adjusts existing monitors only; it does not create a virtual monitor.

## Remote mouse

The GUI's 3DS mouse checkbox is off by default and requires local confirmation each time it is enabled. On the R54 3DS app press Y to toggle circle-pad mouse mode, L for left click and R for right click. The circle pad uses a dead zone and acceleration. The PC uses Windows SendInput; the firmware carries the latest mouse report on the same connection. Buttons release on timeout, disconnect or stop. The open AP is not authenticated; enable mouse control only in a trusted environment. 

## Experimental audio

Enable 3DS audio in the Windows GUI before Start; press SELECT on R54 to start/stop the audio connection. Windows captures the default playback endpoint using WASAPI loopback (not microphone), converts through the Windows audio engine to 24 kHz stereo PCM16 and sends 20 ms blocks (1,920 bytes, 768 kbps excluding overhead). The S3 serves a separate TCP audio socket on 4779, with a bounded three-block queue and per-packet ACK. The 3DS NDSP playback uses three 20 ms wave buffers; stale audio is dropped rather than building an unbounded backlog. Video and audio share USB/radio bandwidth but separate sockets. Audio is optional, disabled by default; audio may need sdmc:/3ds/dspfirm.cdc and must be tested on actual hardware. Capture is the default output mix, not per-game audio. A/V synchronization and end-to-end delay are not yet measured. If audio fails, turn it off and continue video.

The R54 base, mouse revision and audio revision each passed their GitHub Windows GUI compilation/self-test and handheld host regression workflows. These do not compile the S3 or CIA targets or verify Windows audio-device capture, physical input injection, DSP playback, or actual end-to-end latency. The CRT receiver has not been modified. A matching R54 S3, R54 CIA and rebuilt GUI are required for the new features.
