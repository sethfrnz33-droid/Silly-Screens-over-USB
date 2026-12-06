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
    # NuGet WDK tools are not installed on the global PATH. Locate the
    # actual restored x64 tools and SDK binaries before invoking MSBuild.
    $stamp=Get-ChildItem -Path (Join-Path $driver 'packages') -Filter stampinf.exe -File -Recurse | Where-Object {$_.DirectoryName -match '[\\/]x64($|[\\/])'} | Select-Object -First 1
    if(!$stamp){throw 'Restored WDK is missing x64 stampinf.exe.'}
    $toolDirs=@($stamp.DirectoryName)
    foreach($name in @('tracewpp.exe','infverif.exe','inf2cat.exe','signtool.exe','mc.exe','rc.exe')){
        $tool=Get-ChildItem -Path (Join-Path $driver 'packages') -Filter $name -File -Recurse | Where-Object {$_.DirectoryName -match '[\\/]x64($|[\\/])'} | Select-Object -First 1
        if($tool){$toolDirs+=$tool.DirectoryName}
    }
    $env:PATH=(($toolDirs | Select-Object -Unique) -join ';')+';'+$env:PATH
    Write-Host "WDK tool path: $($stamp.DirectoryName)"
    & $msbuild.Source SillyScreensDisplay.vcxproj /m /p:Configuration=$Configuration /p:Platform=x64 /p:PreferredToolArchitecture=x64 /p:SignMode=Off
    if($LASTEXITCODE -ne 0){throw 'Native display driver build failed.'}
    $inf=Get-ChildItem -Path (Join-Path $driver "x64\$Configuration") -Recurse -Filter SillyScreensDisplay.inf -ErrorAction SilentlyContinue | Where-Object {(Test-Path (Join-Path $_.Directory.FullName 'SillyScreensDisplay.dll')) -and (Test-Path (Join-Path $_.Directory.FullName 'SillyScreensDisplay.cat'))} | Select-Object -First 1
    if(!$inf){throw 'Complete driver INF/DLL/CAT package not produced.'}
    $out=Join-Path $PSScriptRoot 'Package'
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    foreach($name in @('SillyScreensDisplay.inf','SillyScreensDisplay.dll','SillyScreensDisplay.cat')){Copy-Item -LiteralPath (Join-Path $inf.Directory.FullName $name) -Destination $out -Force}
    Write-Host "Driver package: $out (unsigned development output; sign before installing)"
} finally {Pop-Location}
