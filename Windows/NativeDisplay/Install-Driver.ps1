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
Write-Host 'Driver staged. Launch SillyScreens.exe as administrator, enable Native USB display and connect the S3.'
