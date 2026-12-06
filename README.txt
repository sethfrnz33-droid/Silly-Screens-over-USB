HISTORICAL RELEASE NOTES — NOT CURRENT INSTALLATION INSTRUCTIONS

For R53 and later, use README.md at the repository root. The current S3
uses ESP-IDF 5.3.1, and the Windows app is SillyScreens.exe. Do not follow
the old Arduino S3 or ZIP installation procedures below.

BRICKCRT R52 — CONTINUOUS 3DS STREAM / STALL DIAGNOSTICS

Install all three R52 components together: reflash S3_USB_Bridge, rebuild and
install BrickCRT-3DS.cia, and use the included Windows launchers. The R44 CRT
receiver is unchanged. Extract the entire ZIP first. SSID BrickCRT-R18 remains
open, DHCP and DNS automatic. Start with Start-3DS-Only.cmd; use
Start-CRT-and-3DS.cmd for simultaneous streaming.

Build CIA in devkitPro MSYS2:
cd /c/Users/Seth/Downloads/BrickCRT_R52_Continuous/BrickCRT-3DS && make clean && make

Performance architecture: R51 stopped after every frame and waited for the
next F request, which couples display time to network and USB round trips.
R52 sends P once per connection, allows up to three complete frames awaiting
render results, and independently replenishes USB upload credits after the
mailbox releases (or acquires with three slots). G/B report displayed/decode
failure; T followed by four timing bytes reports receiver wait, decode, render,
and body time (each saturated at 255 ms). Legacy F/G/B clients remain supported
by the S3 but the new PC launcher emits 240x400 rotated JPEGs, so use R52 CIA.
The picture is still 400x240 RGB24 on the screen; the PC rotates the encoded
image clockwise to match native framebuffer layout. libjpeg-turbo's BGR output
writes contiguous scanlines directly into the framebuffer, with a portable
fallback if JCS_EXTENSIONS is unavailable. New 3DS speedup is requested through
libctru. The target remains 60 displayed FPS, not a measured result.

PSRAM: menu enabled is not proof that the allocator registered the RAM. The
S3 reports flags in Windows and on Serial0: 1 BOARD_HAS_PSRAM, 2 SDK PSRAM
support, 4 psramFound, 8 psramInit success, 16 boot init, 32 octal mode,
64 quad mode. These flags are ORed together; total/free is authoritative for
allocations. R52 calls the normal Arduino psramInit only in a PSRAM-enabled
build; a failed initialization is not forced through by bypassing RAM checks.
Serial0 also prints chip model and actual bytes. Internal RAM video buffering
continues if PSRAM remains unavailable; PSRAM-dependent CRT queue is optional.

Windows disables legacy console QuickEdit selection (which can suspend
console output). An overdue USB upload ACK or absent telemetry triggers
reconnection, rather than leaving the PC waiting indefinitely. These address
possible stall paths; the precise cause of the R51 physical pause is not proven.
Terminal reports actual displayed FPS, S3 TCP write time, 3DS receive/body,
decode, render, PSRAM flags and the existing full USB/CRT/network counters.

R51 and older historical notes below are superseded by the above instructions.

BRICKCRT R51 — 3DS STARTUP / CREDIT FIX AND 60 FPS TARGET
========================================================
Extract the entire ZIP. Reflash S3_USB_Bridge/S3_USB_Bridge.ino only.
Keep the installed R49 CIA and existing CRT firmware. Use the R51 launcher.
In Arduino IDE: ESP32S3 Dev Module, ESP32 core 2.0.17, USB-OTG (TinyUSB),
USB CDC On Boot enabled, CPU 240 MHz, Flash 4 MB. For ESP32-S3R2/N4R2
select Tools > PSRAM > QSPI PSRAM (verify the module marking). See:
https://docs.espressif.com/projects/arduino-esp32/en/latest/troubleshooting.html
The terminal now reports free AND total initialized PSRAM. Zero total means
PSRAM is unavailable; enabling the matching hardware mode is required to
use the 256 KiB CRT queue and three external JPEG buffers.

R50 log diagnosis: DSID incorrectly used elapsed time since USB activity
before the 3DS connected. R51 permits indefinite idle in 3DS-only mode and
retains a five-second timeout for incomplete USB envelopes (PART). D/K
connection/credit records are emitted immediately on state changes. In
non-PSRAM mode, the next credit is released only after the current two-slot
mailbox send completes, preventing a discarded frame from starving the next
request. With three slots, credit is issued when a frame is acquired so
capture and transport overlap. No change to the R49 handheld protocol.

Start-3DS-Only.cmd targets 60 captures/s at an adaptive 3000 kbps JPEG budget;
Start-CRT-and-3DS.cmd targets 60 captures/s at a 2000 kbps JPEG budget, leaving
more shared bandwidth for the CRT. The 400x240 full-colour frame size is
unchanged, JPEG quality adapts between 15 and the configured maximum (65 by
default), and the terminal reports actual encoder quality and displayed FPS.
The budget is a soft target, not an enforced bit rate. Complex content may
exceed it even at minimum quality. No claim of 60 actual displayed FPS:
USB throughput, JPEG decode time, TCP turnaround and model of 3DS matter.
At 60 FPS a 16 KB JPEG needs about 7.68 Mbit/s before framing and overhead;
3000 kbps corresponds to about 6250 bytes per JPEG at 60 FPS.
Optional PowerShell arguments: -HandheldFps 1..60 -HandheldQuality 15..95
-HandheldBudgetKbps 500..10000. Run the 3DS-only launcher first to isolate it.
Actual target compilation and physical performance remain unverified.
See TEST_RESULTS.txt for executed native regressions.

HISTORICAL R50 AND EARLIER NOTES (R51 instructions above supersede them)

BRICKCRT R50 — PSRAM / DUAL DISPLAY STALL RECOVERY
=================================================
Install: extract the entire ZIP. Reflash ONLY S3_USB_Bridge/S3_USB_Bridge.ino.
Keep the already-installed R49 CIA and existing R44 CRT firmware unchanged.
Use the R50 Windows/Start-CRT-and-3DS.cmd or Start-3DS-Only.cmd.
Do not mix the R50 launcher with R49 S3 firmware: R50 uses JPEG upload credits.

Arduino IDE: ESP32S3 Dev Module; Arduino ESP32 2.0.17; USB-OTG (TinyUSB);
USB CDC On Boot enabled; Flash Size 4 MB; PSRAM enabled using the module's
actual PSRAM type (QSPI for an ESP32-S3R2, verify module marking). The 2 MiB
PSRAM is not flash: R50 explicitly allocates buffers with MALLOC_CAP_SPIRAM.
The stock USB CDC receive queue stays internal and its existing 80 KiB/48 KiB
fallback remains unchanged. R50 reserves 256 KiB CRT byte FIFO and three
24,588-byte JPEG slots in external RAM (335,908 bytes total). It keeps CRT
frame order intact; JPEG's active, newest-ready and incoming slots are distinct.
If PSRAM is unavailable the firmware uses legacy synchronous CRT forwarding
and two internal JPEG buffers; terminal warns about PSRAM, and boot UART prints
actual queue capacity. Enable PSRAM rather than relying on that fallback.

R50 changes: bounded nonblocking CRT sends, independent JPEG USB ACK and
CRT ACK, no blocking host wait on a full CRT window, per-acquisition JPEG
credits (one next JPEG in flight, no needless uploads), 24 FPS capture cap in
both modes; same 400x240 / JPEG quality 65 and same open Wi-Fi settings.
USB reply deadline is absolute; USB overflow/reply failures trigger restart,
active stream no-input timeout is 5 s; existing 20 s recovery remains.
Diagnostics: free PSRAM, internal heap, CRT queued/current peak, boot reset
reason, credit used/granted, actual 3DS display FPS and existing network stats.
A credit is issued upon 3DS connection and on each JPEG acquisition, not on
capture or USB completion. Keep the current R49 app: its TCP protocol is unchanged.

Verification: native test results in TEST_RESULTS.txt. Target Arduino/CIA and
Windows C# compilation and physical performance/recovery are not verified.
R49 log shows internal heap as low as 67 KiB and USB queue peak 40567 bytes,
then loss of all S3 responses. These changes address identified architectural
bottlenecks; exact physical USB stall cause is not established.
Reference: https://docs.espressif.com/projects/esp-idf/en/v4.4/esp32s3/api-reference/system/mem_alloc.html
Reference: https://raw.githubusercontent.com/espressif/arduino-esp32/2.0.17/cores/esp32/USBCDC.cpp

HISTORICAL NOTES BELOW (R50 installation instructions above supersede them)

R49 PERFORMANCE UPDATE
Reflash S3_USB_Bridge with the same ESP32-S3 USB-OTG settings as R47.
CRT receiver unchanged; no CRT reflash required. Rebuild/install BrickCRT-3DS CIA.
Use the included Windows/Start-3DS-Only.cmd or Start-CRT-and-3DS.cmd.
Same open SSID, network settings, 400x240 BGR24 framebuffer and JPEG quality.
Changes: 2 ms client polling instead of unconditional VBlank wait; one VBlank
per presented frame, direct decode to backbuffer; batched result+request and
single contiguous header/payload TCP send; avoid server delay after progress.
3DS bottom screen now times header wait, body receipt, decoding and display.
Windows logs USB queue peak, S3 heap and age of pending upload; pending seq is
an identifier, not a queue depth. A connected 3DS-only session with no USB
input progress for 5 seconds now exits and uses existing reconnect recovery.
This timeout does not guarantee recovery from a blocked USB task; watchdog
remains in place. Actual FPS and reason for original stall are not verified.

BrickCRT R48 — 3DS TCP connection fix
=====================================
R47 hardware logs confirmed DHCP/DNS/local HTTP and successful TCP accept,
but zero F requests, followed by recv error 104 (connection reset). The R46
3DS app used getsockopt(SO_ERROR) after nonblocking connect; libctru issue
#412 documents stale error values on an established connection. R48 uses
zero-timeout poll and confirms with connect() success or EISCONN instead.
The first F request is sent immediately after confirmation. The bottom screen
reports initial connect errno, confirmation errno, poll flags and check count.

UPDATE FROM R47: ONLY rebuild and install the 3DS CIA (same title ID).
No S3 or CRT reflash, no Wi-Fi profile changes. Existing R47 launcher works.
  cd /c/Users/Seth/Downloads/BrickCRT_R48_3DS_TCP_Fix/BrickCRT-3DS
  make clean && make
Install BrickCRT-3DS.cia via FBI. Verify the bottom screen says BRICKCRT R48.
Start R47 or bundled Windows/Start-3DS-Only.cmd, or Start-CRT-and-3DS.cmd.
Expect requests, published, TCP sent and displayed counters to increase.
If not, report the terminal and bottom-screen errno/start/check/poll values.
Root cause is a strong source-backed candidate, not confirmed on hardware.
Reference: https://github.com/devkitPro/libctru/issues/412
Reference: https://sources.debian.org/src/retroarch/1.20.0%2Bdfsg-2/libretro-common/net/net_socket.c

Historical initial-install notes (R46/R47, superseded by R48 update above):

BrickCRT R46 — Nintendo 3DS + CRT connection diagnostics
==========================================

Windows desktop -> native USB CDC -> ESP32-S3 -> open local Wi-Fi -> displays.
The 3DS gets a separate JPEG stream, not an enlarged 64-colour CRT frame.
Top LCD: native ordinary 2D mode, 400x240, 24-bit decoded RGB (BGR8 framebuffer).
The bottom LCD reports actual locally decoded/presented FPS, received bandwidth,
sequence, reconnect count and decode errors. JPEG compression is lossy, not
palette reduction. No CRT dithering or palette changes are introduced.

1. S3: flash S3_USB_Bridge/S3_USB_Bridge.ino with Arduino ESP32 2.0.17,
   ESP32-S3 board, USB Mode = USB-OTG (TinyUSB), USB CDC On Boot = Enabled.
   Do not erase NVS. Flash the included CRT_Receiver_PWM64 sketch as well: its
   radio configuration is now open (no password), with the R44 video path intact.
2. Build the 3DS homebrew in devkitPro MSYS2 (not ordinary Windows CMD):
   pacman -S --needed 3ds-dev 3ds-libjpeg-turbo
   cd /c/Users/Seth/Downloads/BrickCRT_R48_3DS_TCP_Fix/BrickCRT-3DS
   make clean && make
   Adjust the extraction path if necessary. On Linux use dkp-pacman as appropriate.
   make builds both BrickCRT-3DS.3dsx and BrickCRT-3DS.cia. CIA packaging
   requires makerom and bannertool on PATH or in devkitPro/tools/bin.
   makerom: https://github.com/3DSGuy/Project_CTR/releases
   bannertool: https://github.com/Steveice10/bannertool/releases
   Install BrickCRT-3DS.cia via FBI on a custom-firmware 3DS.
   For a 3DSX-only build, use make 3dsx. To package an existing build, use
   bash build-cia.sh. No compiled binaries are bundled.
   Homebrew title ID 000400000FBC4500 was selected for this app; check for
   collisions with existing installed titles before installing.
   Install the R48 CIA over the old one (same title ID).
3. On the 3DS, delete the previous secured BrickCRT-R18 Wi-Fi profile and
   recreate it with these settings:
      SSID: BrickCRT-R18
      Security: None (open)
      IP and DNS: automatic (DHCP pool begins at 192.168.83.100)
   CRT remains static 192.168.83.2; S3 is 192.168.83.1.
   If automatic configuration fails, use static 192.168.83.3, subnet
   255.255.255.0, gateway/DNS 192.168.83.1.
   This is an isolated local connection; Internet access is not needed, so
   the system Internet connection test may fail even if local Wi-Fi works.
   Enable wireless and ensure the 3DS uses this saved Wi-Fi profile.
4. On Windows, choose one launcher:
   Windows/Start-Extended-S3.cmd     Existing CRT-only streaming.
   Windows/Start-CRT-and-3DS.cmd     Same extended monitor to both devices.
   Windows/Start-3DS-Only.cmd        Choose a monitor; CRT not required.
   Run only ONE launcher at a time. Open the 3DS app. It connects to
   192.168.83.1 TCP port 4778 and automatically retries if disconnected.
   A: reconnect, B: pause/resume, START: exit.

QUALITY / PERFORMANCE
Both mode defaults to a 12 FPS 3DS capture cap and quality 65; 3DS-only
launches with a 24 FPS cap. Actual display FPS is content/network-dependent.
Optional PowerShell arguments: -HandheldFps 1..30 -HandheldQuality 15..95
-Stretch fills the 400x240 LCD; default preserves source aspect ratio (4:3
source has side bars). Zoom/pan/cursor use the saved Windows/S3 settings;
CRT gamma and quantization do not apply to the 3DS. Video is 2D, not stereo
or 800-column wide mode, and this release does not transmit audio or input.
Example from Windows PowerShell (project's Windows folder):
  powershell -ExecutionPolicy Bypass -File .\Start-Stream.ps1 -HandheldOnly -Monitor 1 -HandheldFps 30 -HandheldQuality 75

TRANSPORT
The S3 AP now supports two clients. The existing CRT wire protocol is unchanged.
The compatible R45 protocol retains opt-in BR45BOTH and BR45ONLY sessions, plus BD45 JPEG records
(4-byte magic, 4-byte sequence, 4-byte little-endian length, JPEG payload).
JPEG encoder retries at lower quality to fit 24 KiB. If even quality 15
exceeds this size, that frame is skipped, not truncated. Two 24 KiB S3
buffers are allocated on demand and reused until restart. The client requests
one frame at a time with 'F'. The server uses a separate task; a slow client
cannot block CRT socket I/O directly. A completed incoming JPEG replaces the
latest unsent JPEG, or is discarded if the other buffer is in flight.
The host permits one JPEG upload outstanding, counts its size against the
existing 44,000-byte combined outstanding budget, and handles J upload ACKs
separately from A CRT display ACKs. D indicates 3DS TCP connection status. J is
not proof of display. R46 adds independent 5-byte diagnostics and
G/B client result messages (successful display or JPEG decode failure). The two displays share USB and Wi-Fi bandwidth, so dual
mode can reduce CRT FPS; the 3DS-only mode avoids competing video traffic.

VERIFICATION
See TEST_RESULTS.txt. Native C++ bridge tests simulate hardware; native JPEG
encoder/decoder test uses real libjpeg. Device-side server task and Windows
GDI/C# streamer require actual target builds and physical testing. devkitARM,
Arduino toolchain and Windows PowerShell compiler are unavailable in the
build environment; no target binaries are represented as compiled or tested.

R46 DIAGNOSTICS
---------------
Run Start-CRT-and-3DS.cmd (not CRT-only Start-Extended-S3.cmd).
The terminal explicitly reports if 3DS mode is OFF.
Every two seconds it shows PC capture attempts, oversized JPEG skips, latest
JPEG bytes, upload rate, TCP listener stage, AP station count (includes CRT),
3DS peer address, most recent server failure/errno and lifetime S3 counters:
requests -> USB JPEG -> published mailbox -> TCP sent -> displayed.
A published frame can supersede an unsent frame; a TCP send is not proof of
rendering. Displayed counts come from the R46 3DS application after decode and
framebuffer swap. An old R45 app will not return display/decode result bytes.
If the AP station count is only 1 in dual mode, the 3DS may not have associated.
If two stations appear but there is no peer, check 3DS IP and app connection
status. If requests increase but USB JPEG stays flat, inspect PC capture and
upload diagnostics. If TCP sent increases but displayed stays flat, inspect
the 3DS bottom-screen status, errors and byte counters. Use Start-3DS-Only.cmd
to isolate the handheld without requiring the CRT.
The 3DS bottom screen reports Wi-Fi bars, local IP, socket errno, last failure,
requests, received headers/complete JPEGs, progress and display statistics.
The AP is intentionally unencrypted; any nearby client may access the stream.
DHCP default in Arduino ESP32 2.0.17 began at AP IP + 1, conflicting with the
CRT's static address if the 3DS accepted that lease. DHCP now starts at .100.

R47 LOCAL NETWORK / 3DS SETUP
-----------------------------
Reflash ONLY S3_USB_Bridge from the extracted R47 directory, then use the
R47 Windows Start-CRT-and-3DS.cmd or Start-3DS-Only.cmd launcher. Existing
R46 CIA and CRT receiver are byte-identical and do not need reflashing.
Delete the old 3DS connection profile and create a new one:
  SSID BrickCRT-R18, security None, IP auto, DNS auto, proxy None.
  AP and gateway 192.168.83.1, netmask 255.255.255.0.
  DHCP addresses 192.168.83.100 through 192.168.83.120; CRT static .2.
  DNS 192.168.83.1; UDP port 53, local HTTP connection check TCP port 80.
R47 sets and reads back DHCP DNS, router and lease pool settings. DNS resolves
only conntest.nintendowifi.net and brickcrt.lan to the S3; other domains return
NXDOMAIN. The S3 serves a local compatibility response to the 3DS HTTP check
(not real internet connectivity). No general forwarding or internet access.
If auto settings fail, manual fallback: IP 192.168.83.50, mask 255.255.255.0,
gateway 192.168.83.1, primary and secondary DNS 192.168.83.1, proxy None.
Manual .50 is outside DHCP and does not conflict with CRT .2.
S3 UART Serial0 115200 reports DHCP config result, assigned IPs, Wi-Fi station
association/disassociation, DNS and HTTP listener failures and probe requests.
New Windows diagnostic line: DHCP verified, DNS/HTTP listener flags, lifetime
lease count, most recent lease IP, DNS replies, local HTTP probe request count.
These are distinct from video TCP connection and JPEG display ACKs. A manual
IP does not generate a DHCP lease. A successful HTTP response is not proof
that the 3DS has working internet, nor that video is displaying.
3DS firmware may use additional network checks; physical connection and setup
success are unverified. No upstream internet service is provided.
