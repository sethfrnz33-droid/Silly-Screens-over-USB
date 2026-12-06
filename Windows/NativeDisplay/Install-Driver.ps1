param([string]$Inf=(Join-Path $PSScriptRoot 'Package\SillyScreensDisplay.inf'))
$ErrorActionPreference='Stop'
$id=[Security.Principal.WindowsIdentity]::GetCurrent()
if(!([Security.Principal.WindowsPrincipal]::new($id)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Run this installer from Administrator PowerShell.'}
$Inf=(Resolve-Path $Inf).Path
$cat=Join-Path (Split-Path $Inf) 'SillyScreensDisplay.cat'
if(!(Test-Path $cat)){throw 'Missing signed driver catalog. Build and sign the package before installation.'}
$signature=Get-AuthenticodeSignature $cat
if($signature.Status -ne 'Valid'){throw "Driver catalog is not trusted: $($signature.Status). No security settings will be changed."}
& pnputil.exe /add-driver $Inf /install
if($LASTEXITCODE -ne 0){throw "PnPUtil failed: $LASTEXITCODE"}
# Install only the first-party enumerator in an administrator-controlled location.
$source=Join-Path $PSScriptRoot 'SillyScreensDisplayHost.exe'
if(!(Test-Path $source)){throw 'Build Windows\Build-SillyScreens.ps1 first; the native display service executable is missing.'}
$destination=Join-Path $env:ProgramFiles 'SillyScreens\NativeDisplay'
New-Item -ItemType Directory -Path $destination -Force | Out-Null
$parent=Split-Path $destination
foreach($dir in @($parent,$destination)){
    if((Get-Item -LiteralPath $dir).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Refusing a reparse-point service installation directory.'}
    # Restrict writes to SYSTEM and Administrators; normal users may read.
    & icacls.exe $dir /inheritance:r /grant:r '*S-1-5-18:(OI)(CI)F' '*S-1-5-32-544:(OI)(CI)F' '*S-1-5-32-545:(OI)(CI)RX'
    if($LASTEXITCODE -ne 0){throw 'Failed to protect service directory.'}
}
$name='SillyScreensDisplayHost'
$existing=Get-Service -Name $name -ErrorAction SilentlyContinue
if($existing){Stop-Service -Name $name -ErrorAction Stop; $existing.WaitForStatus('Stopped',[TimeSpan]::FromSeconds(15))}
$exe=Join-Path $destination 'SillyScreensDisplayHost.exe'
if(Test-Path $exe){Remove-Item -LiteralPath $exe -Force}
Copy-Item -LiteralPath $source -Destination $exe
$bin='"'+$exe+'"'
if($existing){& sc.exe config $name binPath= $bin start= auto obj= LocalSystem}else{& sc.exe create $name binPath= $bin start= auto obj= LocalSystem DisplayName= 'Silly Screens USB Display'}
if($LASTEXITCODE -ne 0){throw 'Service registration failed.'}
Start-Service -Name $name
Write-Host 'Installed native driver and USB monitor service. Plug in the S3; Windows should enumerate the display. Use the administrator GUI for development frame access.'
