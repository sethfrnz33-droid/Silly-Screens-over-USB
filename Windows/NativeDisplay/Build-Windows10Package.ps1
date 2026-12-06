# Repackage the existing x64 driver binary with the corrected INF, then create
# and sign a fresh catalog. Does not change system trust or boot configuration.
param([string]$Previous=(Join-Path $HOME 'Downloads\SillyScreens-R57-Native-Test\Windows\NativeDisplay'))
$ErrorActionPreference='Stop'
$old=Join-Path $Previous 'Package'
$oldInf=Join-Path $old 'SillyScreensDisplay.inf'
$oldDll=Join-Path $old 'SillyScreensDisplay.dll'
$oldCat=Join-Path $old 'SillyScreensDisplay.cat'
$signature=Get-AuthenticodeSignature -FilePath $oldCat
if($signature.Status -ne 'Valid' -or !$signature.SignerCertificate){throw 'Existing development catalog is not trusted.'}
$thumb=$signature.SignerCertificate.Thumbprint
$cert=Get-Item "Cert:\CurrentUser\My\$thumb"
if(!$cert.HasPrivateKey){throw 'Existing development signing private key is unavailable.'}
$oldText=Get-Content -LiteralPath $oldInf -Raw
$ver=[regex]::Match($oldText,'(?im)^\s*DriverVer\s*=\s*([^\r\n;]+)').Groups[1].Value.Trim()
$umdf=[regex]::Match($oldText,'(?im)^\s*UmdfLibraryVersion\s*=\s*([^\r\n;]+)').Groups[1].Value.Trim()
if($ver -notmatch '^\d{1,2}/\d{1,2}/\d{4}\s*,\s*\d+\.\d+\.\d+\.\d+$' -or $umdf -notmatch '^\d+\.\d+(\.\d+)?$'){throw 'Original stamped INF lacks valid version information.'}
$template=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'Driver\SillyScreensDisplay.inf') -Raw
$template=$template.Replace('NT$ARCH$','NTamd64').Replace('$UMDFVERSION$',$umdf)
$template=[regex]::Replace($template,'(?im)^DriverVer=.*$',"DriverVer=$ver")
$out=Join-Path $PSScriptRoot 'Package-Win10'
New-Item -ItemType Directory -Path $out -Force | Out-Null
Copy-Item -LiteralPath $oldDll -Destination $out -Force
Set-Content -LiteralPath (Join-Path $out 'SillyScreensDisplay.inf') -Value $template -Encoding Ascii
$cat=Join-Path $out 'SillyScreensDisplay.cat'
if(Test-Path -LiteralPath $cat){Remove-Item -LiteralPath $cat -Force}
function Find-Tool([string]$name){
    $cmd=Get-Command $name -ErrorAction SilentlyContinue
    if($cmd){return $cmd.Source}
    $roots=@($Previous,(Join-Path $PSScriptRoot 'Driver\packages'),(Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10\bin'))
    $found=foreach($r in $roots){if(Test-Path -LiteralPath $r){Get-ChildItem -LiteralPath $r -Recurse -File -Filter $name -ErrorAction SilentlyContinue}}
    $x64=$found | Where-Object {$_.DirectoryName -match '\\x64(\\|$)'} | Select-Object -First 1
    if($x64){return $x64.FullName}
    if($name -eq 'inf2cat.exe'){$other=$found | Select-Object -First 1;if($other){return $other.FullName}}
}
$inf2cat=Find-Tool 'inf2cat.exe'
if(!$inf2cat){
    $nuget=Join-Path $Previous 'nuget.exe'
    if(!(Test-Path -LiteralPath $nuget)){throw 'NuGet.exe missing from the previous signing setup.'}
    $packages=Join-Path $PSScriptRoot 'Driver\packages'
    & $nuget install Microsoft.Windows.WDK.x64 -Version 10.0.28000.3231 -OutputDirectory $packages -NonInteractive
    if($LASTEXITCODE -ne 0){throw 'WDK tool download failed.'}
    $inf2cat=Find-Tool 'inf2cat.exe'
}
if(!$inf2cat){throw 'Inf2Cat not found in installed WDK tools.'}
$signTool=Find-Tool 'signtool.exe'
if(!$signTool){throw 'SignTool not found in existing SDK tools.'}
& $inf2cat "/driver:$out" /os:10_VB_X64 /uselocaltime
if($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $cat)){throw 'Windows 10 catalog generation failed.'}
& (Join-Path $PSScriptRoot 'Sign-DevelopmentDriver.ps1') -Thumbprint $thumb -Package $out -SignTool $signTool
& (Join-Path $PSScriptRoot 'Install-Driver.ps1') -Inf (Join-Path $out 'SillyScreensDisplay.inf')
& pnputil.exe /scan-devices
if($LASTEXITCODE -ne 0){throw 'Device rescan failed.'}
Write-Host 'Windows 10 package installed; check display device status.'
