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
Copy-Item -LiteralPath $source -Destination $exe
if($existing){Set-Service -Name $name -StartupType Automatic}
else{New-Service -Name $name -BinaryPathName $bin -StartupType Automatic -DisplayName 'Silly Screens USB Display' | Out-Null}
Start-Service -Name $name
Write-Host 'Installed native driver and USB monitor service. Plug in the S3; Windows should enumerate the display. Use the administrator GUI for development frame access.'
