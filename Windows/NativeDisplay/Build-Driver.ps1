param([ValidateSet('Debug','Release')][string]$Configuration='Release',[switch]$Bottom)
$ErrorActionPreference='Stop'
$driver=Join-Path $PSScriptRoot 'Driver'
$project='SillyScreensDisplay'
if($Bottom){
    # Build a second driver from the same source in its own output directory.
    # Distinct service, hardware ID and DeviceGroupId keep frame mailboxes isolated.
    $stage=Join-Path $PSScriptRoot 'BottomDriver-build'
    New-Item -ItemType Directory -Path $stage -Force | Out-Null
    foreach($name in @('Driver.cpp','Driver.h','FrameExchange.h','Trace.h','Directory.Build.props','packages.config')){
        Copy-Item -LiteralPath (Join-Path $driver $name) -Destination $stage -Force
    }
    $project='SillyScreensBottomDisplay'
    $inf=(Get-Content -LiteralPath (Join-Path $driver 'SillyScreensDisplay.inf') -Raw).Replace('SillyScreensDisplay',$project).Replace('Silly Screens USB Display','Silly Screens Bottom Display')
    Set-Content -LiteralPath (Join-Path $stage ($project+'.inf')) -Value $inf -Encoding Ascii
    $proj=(Get-Content -LiteralPath (Join-Path $driver 'SillyScreensDisplay.vcxproj') -Raw).Replace('SillyScreensDisplay',$project).Replace('2D54CB75-8B17-4F11-97DC-847B0244CD46','54DD33E8-CE07-4FB3-B4E6-3C4A2F2E9B10').Replace('/D_ATL_NO_WIN_SUPPORT','/DSILLY_BOTTOM_DISPLAY /D_ATL_NO_WIN_SUPPORT')
    Set-Content -LiteralPath (Join-Path $stage ($project+'.vcxproj')) -Value $proj -Encoding UTF8
    $driver=$stage
}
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
    & $msbuild.Source ($project+'.vcxproj') /m /p:Configuration=$Configuration /p:Platform=x64 /p:PreferredToolArchitecture=x64 /p:SignMode=Off
    if($LASTEXITCODE -ne 0){throw 'Native display driver build failed.'}
    $inf=Get-ChildItem -Path (Join-Path $driver "x64\$Configuration") -Recurse -Filter ($project+'.inf') -ErrorAction SilentlyContinue | Where-Object {(Test-Path (Join-Path $_.Directory.FullName ($project+'.dll'))) -and (Test-Path (Join-Path $_.Directory.FullName ($project+'.cat')))} | Select-Object -First 1
    if(!$inf){throw 'Complete driver INF/DLL/CAT package not produced.'}
    $out=Join-Path $PSScriptRoot $(if($Bottom){'Package-Bottom'}else{'Package'})
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    foreach($name in @(($project+'.inf'),($project+'.dll'),($project+'.cat'))){Copy-Item -LiteralPath (Join-Path $inf.Directory.FullName $name) -Destination $out -Force}
    Write-Host "Driver package: $out (unsigned development output; sign before installing)"
} finally {Pop-Location}
