$ErrorActionPreference='Stop'
$id=[Security.Principal.WindowsIdentity]::GetCurrent()
if(!([Security.Principal.WindowsPrincipal]::new($id)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Run from Administrator PowerShell.'}
$name='SillyScreensDisplayHost'
$service=Get-Service -Name $name -ErrorAction SilentlyContinue
if($service){
    Stop-Service -Name $name
    $service.WaitForStatus('Stopped',[TimeSpan]::FromSeconds(15))
    & sc.exe delete $name
    if($LASTEXITCODE -ne 0){throw 'Could not unregister Silly Screens display service.'}
}
$drivers=Get-WindowsDriver -Online | Where-Object { (Split-Path $_.OriginalFileName -Leaf) -eq 'SillyScreensDisplay.inf' -and $_.ProviderName -eq 'Silly Screens' }
foreach($driver in $drivers){
    if($driver.Driver -notmatch '^oem\d+\.inf$'){throw 'Unexpected driver package identity.'}
    & pnputil.exe /delete-driver $driver.Driver /uninstall
    if($LASTEXITCODE -ne 0){throw "Could not remove $($driver.Driver)."}
}
Write-Host 'Native display service and matching driver packages removed. Existing monitors and S3 serial/HID drivers were not modified.'
