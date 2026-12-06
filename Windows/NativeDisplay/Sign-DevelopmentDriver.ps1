# Optional development-only signing with an EXISTING trusted code-signing certificate.
# Does not create a root of trust, import certificates or change Secure Boot/test mode.
param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9A-Fa-f]{40}$')][string]$Thumbprint,
    [string]$Package=(Join-Path $PSScriptRoot 'Package'),
    [string]$SignTool=''
)
$ErrorActionPreference='Stop'
$certificate=Get-Item -LiteralPath "Cert:\CurrentUser\My\$Thumbprint" -ErrorAction Stop
if(!$certificate.HasPrivateKey -or $certificate.NotAfter -le (Get-Date)){throw 'The certificate must have an accessible private key and be valid.'}
if(!(Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert | Where-Object {$_.Thumbprint -eq $Thumbprint})){throw 'Certificate does not permit code signing.'}
if(!$SignTool){
    $command=Get-Command signtool.exe -ErrorAction SilentlyContinue
    if($command){$SignTool=$command.Source}
    else {
        $tools=Join-Path $PSScriptRoot 'Driver\packages'
        $tool=Get-ChildItem -Path $tools -Filter signtool.exe -Recurse -File -ErrorAction SilentlyContinue | Where-Object {$_.DirectoryName -match '[\\/]x64($|[\\/])'} | Select-Object -First 1
        if($tool){$SignTool=$tool.FullName}
    }
}
if(!$SignTool -or !(Test-Path -LiteralPath $SignTool)){throw 'Supply -SignTool with the Windows SDK signtool.exe path.'}
$cat=(Resolve-Path (Join-Path $Package 'SillyScreensDisplay.cat')).Path
& $SignTool sign /fd SHA256 /s My /sha1 $Thumbprint $cat
if($LASTEXITCODE -ne 0){throw 'Catalog signing failed.'}
& $SignTool verify /pa /v $cat
if($LASTEXITCODE -ne 0){throw 'The signature is not trusted on this computer. No trust or boot settings were changed.'}
Write-Host 'Catalog signed and Authenticode verified. Windows PnP policy still determines whether this development driver can load.'
