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
$pnpResult=$LASTEXITCODE
if($pnpResult -eq 259){
    # ERROR_NO_MORE_ITEMS: package staged, but no applicable upgrade.
    # Service installation must also work before the USB device is connected.
    Write-Host 'No applicable driver upgrade; continuing with service installation.'
}elseif($pnpResult -eq 3010){
    Write-Warning 'Driver installation requires a Windows restart.'
}elseif($pnpResult -ne 0){throw "PnPUtil failed: $pnpResult"}
# Install only the first-party enumerator in an administrator-controlled location.
$source=Join-Path $PSScriptRoot 'SillyScreensDisplayHost.exe'
if(!(Test-Path $source)){throw 'Build Windows\Build-SillyScreens.ps1 first; the native display service executable is missing.'}
$callbackSource=Join-Path $PSScriptRoot 'SillyScreensNativeCallback.dll'
if(!(Test-Path -LiteralPath $callbackSource)){throw 'Build Windows\Build-SillyScreens.ps1 first; native callback DLL missing.'}
if((Get-FileHash -LiteralPath $callbackSource -Algorithm SHA256).Hash -ne '537D578884D38B65D84F70AEF3F8A67F46006B2CD883A28B581FA40A7F75A43A'){throw 'Native callback DLL checksum mismatch.'}
$parent=Join-Path $env:ProgramFiles 'SillyScreens'
$destination=Join-Path $parent 'NativeDisplay'
function Protect-Directory([string]$dir){
    if(Test-Path -LiteralPath $dir){
        $item=Get-Item -LiteralPath $dir
        if(!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Invalid or reparse-point service installation directory.'}
    }else{New-Item -ItemType Directory -Path $dir | Out-Null}
    $security=New-Object Security.AccessControl.DirectorySecurity
    $security.SetAccessRuleProtection($true,$false)
    $admins=[Security.Principal.SecurityIdentifier]::new('S-1-5-32-544')
    $security.SetOwner($admins)
    foreach($entry in @(@('S-1-5-18','FullControl'),@('S-1-5-32-544','FullControl'),@('S-1-5-32-545','ReadAndExecute'))){
        $sid=[Security.Principal.SecurityIdentifier]::new($entry[0])
        $rule=[Security.AccessControl.FileSystemAccessRule]::new($sid,$entry[1],'ContainerInherit,ObjectInherit','None','Allow')
        $security.AddAccessRule($rule)
    }
    Set-Acl -LiteralPath $dir -AclObject $security
}
Protect-Directory $parent
Protect-Directory $destination
$name='SillyScreensDisplayHost'
$exe=Join-Path $destination 'SillyScreensDisplayHost.exe'
$bin='"'+$exe+'"'
$existing=Get-Service -Name $name -ErrorAction SilentlyContinue
if($existing){
    $registered=(Get-CimInstance Win32_Service -Filter "Name='$name'").PathName
    if($registered -ne $bin){throw 'Existing service points to a different executable; refusing to overwrite it.'}
    Stop-Service -Name $name -ErrorAction Stop
    $existing.WaitForStatus('Stopped',[TimeSpan]::FromSeconds(15))
}
if(Test-Path -LiteralPath $exe){
    if((Get-Item -LiteralPath $exe).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Refusing a reparse-point executable.'}
    Remove-Item -LiteralPath $exe -Force
}
$callbackDest=Join-Path $destination 'SillyScreensNativeCallback.dll'
if(Test-Path -LiteralPath $callbackDest){if((Get-Item -LiteralPath $callbackDest).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Refusing reparse-point callback DLL.'};Remove-Item -LiteralPath $callbackDest -Force}
Copy-Item -LiteralPath $callbackSource -Destination $callbackDest
Copy-Item -LiteralPath $source -Destination $exe
if($existing){Set-Service -Name $name -StartupType Automatic}
else{New-Service -Name $name -BinaryPathName $bin -StartupType Automatic -DisplayName 'Silly Screens USB Display' | Out-Null}
Start-Service -Name $name
Write-Host 'Installed native driver and USB monitor service. Plug in the S3; Windows should enumerate the display. Use the administrator GUI for development frame access.'
