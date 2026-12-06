# Stage the optional independent bottom display driver using an existing
# trusted development code-signing certificate. Does not replace the top driver,
# create certificates, change Windows boot policy, or install another service.
param(
    [string]$Package=(Join-Path $HOME 'Downloads\SillyScreens-unsigned-bottom-driver'),
    [string]$Thumbprint='',
    [string]$SignTool=''
)
$ErrorActionPreference='Stop'
if(!([Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Run in Administrator PowerShell.'}
if(Test-Path -LiteralPath $Package -PathType Leaf){
    if([IO.Path]::GetExtension($Package) -ne '.zip'){throw 'Expected the bottom driver artifact ZIP or directory.'}
    $folder=Join-Path $HOME ('Downloads\SillyScreens-Bottom-'+[guid]::NewGuid())
    Expand-Archive -LiteralPath $Package -DestinationPath $folder
    $Package=$folder
}
$inf=Get-ChildItem -LiteralPath $Package -Recurse -File -Filter SillyScreensBottomDisplay.inf | Select-Object -First 1
if(!$inf){throw 'Bottom driver artifact is missing SillyScreensBottomDisplay.inf.'}
$cat=Join-Path $inf.DirectoryName 'SillyScreensBottomDisplay.cat'
$dll=Join-Path $inf.DirectoryName 'SillyScreensBottomDisplay.dll'
if(!(Test-Path -LiteralPath $cat) -or !(Test-Path -LiteralPath $dll)){throw 'Incomplete bottom driver artifact.'}
$old=Join-Path $HOME 'Downloads\SillyScreens-R57-Native-Test\Windows\NativeDisplay'
if(!$Thumbprint){
    $oldCat=Join-Path $old 'Package\SillyScreensDisplay.cat'
    if(Test-Path -LiteralPath $oldCat){$sig=Get-AuthenticodeSignature -FilePath $oldCat;if($sig.Status -eq 'Valid'){$Thumbprint=$sig.SignerCertificate.Thumbprint}}
}
if(!$Thumbprint){
    $candidates=@(Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert | Where-Object {$_.Subject -eq 'CN=Silly Screens Development' -and $_.HasPrivateKey -and $_.NotAfter -gt (Get-Date) -and (Test-Path "Cert:\LocalMachine\Root\$($_.Thumbprint)") -and (Test-Path "Cert:\LocalMachine\TrustedPublisher\$($_.Thumbprint)")})
    if($candidates.Count -ne 1){throw 'Pass -Thumbprint for the existing trusted Silly Screens development signing certificate.'}
    $Thumbprint=$candidates[0].Thumbprint
}
$cert=Get-Item "Cert:\CurrentUser\My\$Thumbprint"
if(!$cert.HasPrivateKey -or $cert.NotAfter -le (Get-Date) -or !(Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert | Where-Object {$_.Thumbprint -eq $Thumbprint})){throw 'Existing certificate cannot sign code.'}
if(!(Test-Path "Cert:\LocalMachine\Root\$Thumbprint") -or !(Test-Path "Cert:\LocalMachine\TrustedPublisher\$Thumbprint")){throw 'Existing development signer is not trusted by Windows; no trust settings were changed.'}
if(!$SignTool){
    $cmd=Get-Command signtool.exe -ErrorAction SilentlyContinue
    if($cmd){$SignTool=$cmd.Source}
    else{
        $roots=@($old,(Join-Path $PSScriptRoot 'Driver\packages'),(Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10\bin'))
        $tools=foreach($root in $roots){if(Test-Path -LiteralPath $root){Get-ChildItem -LiteralPath $root -Recurse -File -Filter signtool.exe -ErrorAction SilentlyContinue}}
        $tool=$tools | Where-Object {$_.DirectoryName -match '\\x64(\\|$)'} | Select-Object -First 1
        if($tool){$SignTool=$tool.FullName}
    }
}
if(!$SignTool){throw 'Pass -SignTool for the existing Windows SDK signing utility.'}
$current=Get-AuthenticodeSignature -FilePath $cat
if($current.Status -ne 'Valid' -or $current.SignerCertificate.Thumbprint -ne $Thumbprint){
    & $SignTool sign /fd SHA256 /s My /sha1 $Thumbprint $cat
    if($LASTEXITCODE -ne 0){throw 'Bottom catalog signing failed.'}
}
& $SignTool verify /pa /v $cat
if($LASTEXITCODE -ne 0 -or (Get-AuthenticodeSignature -FilePath $cat).Status -ne 'Valid'){throw 'Bottom catalog signature is not trusted.'}
& pnputil.exe /add-driver $inf.FullName /install
$result=$LASTEXITCODE
if($result -eq 3010){Write-Warning 'Restart required before enabling the bottom display.'}
elseif($result -ne 0 -and $result -ne 259){throw "Bottom driver installation failed: $result"}
Write-Host 'Bottom driver staged. Open the Administrator GUI and enable Independent bottom display; choose Extend in Windows Display Settings if necessary.'
