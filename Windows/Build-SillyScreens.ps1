$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
& (Join-Path $root 'NativeDisplay\Build-NativeCallback.ps1')
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (!(Test-Path $csc)) { $csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework\v4.0.30319\csc.exe' }
if (!(Test-Path $csc)) { throw '.NET Framework 4.x compiler was not found.' }
$out = Join-Path $root 'SillyScreens.exe'
$source = Join-Path $root 'SillyScreens.cs'
$native = Join-Path $root 'NativeDisplay\NativeDisplay.cs'
& $csc /nologo /target:winexe /platform:anycpu /optimize+ "/out:$out" /reference:System.dll /reference:System.Core.dll /reference:System.Drawing.dll /reference:System.Windows.Forms.dll /reference:System.Management.dll /reference:Microsoft.CSharp.dll /reference:System.ServiceProcess.dll $source $native
if ($LASTEXITCODE -ne 0) { throw 'Silly Screens compilation failed.' }
$service = Join-Path $root 'NativeDisplay\NativeDisplayService.cs'
$serviceOut = Join-Path $root 'NativeDisplay\SillyScreensDisplayHost.exe'
& $csc /nologo /target:exe /platform:anycpu /optimize+ "/out:$serviceOut" /reference:System.dll /reference:System.Core.dll /reference:System.Drawing.dll /reference:System.Windows.Forms.dll /reference:System.Management.dll /reference:System.ServiceProcess.dll $native $service
if ($LASTEXITCODE -ne 0) { throw 'Native display service compilation failed.' }
$test = Start-Process -FilePath $out -ArgumentList '--self-test' -Wait -PassThru
if ($test.ExitCode -ne 0) { throw "Streaming engine self-test failed. See $env:TEMP\SillyScreens-self-test-error.txt" }
Write-Host "Built and tested $out"
