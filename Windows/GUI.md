# Silly Screens Windows app

Run `Build-SillyScreens.ps1` once using Windows PowerShell. It uses the Windows .NET Framework C# compiler, builds a native WinForms GUI executable, and runs the original engine's quantizer self-test. No MSYS2, Arduino, PowerShell console during streaming, or additional runtime install is required on Windows with .NET Framework 4.x.

Double-click `SillyScreens.exe` in the Windows directory. Choose the USB port, source monitor and output (3DS, CRT or both), then Start. Stop requests a normal streaming shutdown; allow pending frame timeouts to complete. Configuration is remembered in LocalAppData. The log can be copied with one click.

The executable loads the current checked-out `Start-Stream.ps1` C# engine in-process, adapts its console I/O to the GUI, and compiles it in memory; it does not launch PowerShell or the old terminal streamer. Git pull updates the engine, so the same executable can be reused as long as the public engine interface is compatible. Rebuild after GUI changes. Close and reopen the app after pulling an update. Keep the EXE in the Windows directory, beside Start-Stream.ps1. No automatic download of code is performed.

To test from a shell: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Build-SillyScreens.ps1`.

Actual Windows device streaming and native GUI compilation must be verified on Windows. The EXE is generated locally and is not a committed binary.
