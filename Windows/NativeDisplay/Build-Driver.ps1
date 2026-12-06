param([ValidateSet('Debug','Release')][string]$Configuration='Release')
$ErrorActionPreference='Stop'
$driver=Join-Path $PSScriptRoot 'Driver'
Push-Location $driver
try {
    $msbuild=Get-Command msbuild.exe -ErrorAction SilentlyContinue
    if(!$msbuild){throw 'Run in a Visual Studio Developer PowerShell with C++ build tools and WDK support.'}
    $nuget=Get-Command nuget.exe -ErrorAction SilentlyContinue
    if(!$nuget){throw 'NuGet.exe is required for the pinned SDK/WDK packages.'}
    & $nuget.Source restore packages.config -PackagesDirectory packages -NonInteractive
    if($LASTEXITCODE -ne 0){throw 'WDK package restore failed.'}
    & $msbuild.Source SillyScreensDisplay.vcxproj /m /p:Configuration=$Configuration /p:Platform=x64 /p:SignMode=Off
    if($LASTEXITCODE -ne 0){throw 'Native display driver build failed.'}
    $inf=Get-ChildItem -Path (Join-Path $driver "x64\$Configuration") -Recurse -Filter SillyScreensDisplay.inf -ErrorAction SilentlyContinue | Where-Object {Test-Path (Join-Path $_.Directory.FullName 'SillyScreensDisplay.dll')} | Select-Object -First 1
    if(!$inf){throw 'Driver INF/DLL package not produced.'}
    $out=Join-Path $PSScriptRoot 'Package'
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    Copy-Item (Join-Path $inf.Directory.FullName '*') $out -Force
    Write-Host "Driver package: $out (unsigned development output; sign before installing)"
} finally {Pop-Location}
