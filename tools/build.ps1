# SPDX-License-Identifier: MIT
# Builds the driver and its real-Windows test with Visual Studio's compiler and the WDK. Usage: tools/build.ps1 [-Out folder] [-Arch x64|arm64]
param([string]$Out = "$PSScriptRoot/../out", [string]$Version = '0.1.0.0', [ValidateSet('x64', 'arm64')][string]$Arch = 'x64')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$kits = "${env:ProgramFiles(x86)}\Windows Kits\10"
$sdk = Get-ChildItem "$kits\Include" -Directory | Where-Object { Test-Path "$($_.FullName)\shared\vhf.h" } | Sort-Object { [version]$_.Name } | Select-Object -Last 1 -ExpandProperty Name
if (-not $sdk) { throw 'The Windows Driver Kit is not installed.' }
$wdf = '2.15'
if (-not (Test-Path "$kits\Include\wdf\umdf\$wdf\wdf.h")) { throw "UMDF $wdf headers not found." }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Write-Host "Kit $sdk, Visual Studio in $vs"
Remove-Item $Out -Recurse -Force -ErrorAction SilentlyContinue
foreach ($d in 'package', 'obj', 'tests') { [void](New-Item -ItemType Directory -Force "$Out/$d") }
$Out = (Resolve-Path $Out).Path

$common = '/nologo /std:c++20 /permissive- /W4 /WX /O2 /MT /EHsc /DUNICODE /D_UNICODE'
$parts = $Version.Split('.')
$cmd = @(
    '@echo off'
    "call `"$vs\VC\Auxiliary\Build\$(if ($Arch -eq 'x64') { 'vcvars64' } else { 'vcvarsamd64_arm64' }).bat`" $sdk || exit /b 1"
    "cl $common /guard:cf /DUMDF_VERSION_MAJOR=2 /DUMDF_VERSION_MINOR=15 /external:W0 /external:I `"$kits\Include\wdf\umdf\$wdf`" /I `"$root\driver`" /Fo`"$Out\obj\\`" `"$root\driver\driver.cpp`" `"$root\driver\xbox.cpp`" `"$root\driver\report_pump.cpp`" /LD /link /guard:cf /OUT:`"$Out\package\EstradeGamepad.dll`" /IMPLIB:`"$Out\obj\EstradeGamepad.lib`" /EXPORT:FxDriverEntryUm /LIBPATH:`"$kits\Lib\wdf\umdf\$Arch\$wdf`" WdfDriverStubUm.lib VhfUm.lib cfgmgr32.lib ntdll.lib || exit /b 1"
    "cl $common /I `"$root\driver`" /Fo`"$Out\obj\\`" `"$root\tests\logic.cpp`" `"$root\driver\xbox.cpp`" `"$root\driver\report_pump.cpp`" /link /OUT:`"$Out\tests\logic.exe`" || exit /b 1"
    "cl /nologo /std:c++20 /O2 /MT /EHsc /I `"$root\third_party\ViGEmClient\include`" /I `"$root\driver`" /Fo`"$Out\obj\\`" `"$root\tests\windows.cpp`" `"$root\driver\xbox.cpp`" `"$root\third_party\ViGEmClient\src\ViGEmClient.cpp`" /link /OUT:`"$Out\tests\windows.exe`" setupapi.lib xinput.lib user32.lib cfgmgr32.lib hid.lib winmm.lib || exit /b 1"
)
[IO.File]::WriteAllLines("$Out\obj\build.cmd", $cmd)
& cmd.exe /c "$Out\obj\build.cmd"
if ($LASTEXITCODE) { throw "Compilation failed ($LASTEXITCODE)." }

$inf = [IO.File]::ReadAllText("$root\driver\EstradeGamepad.inf") -replace '(?m)^DriverVer=.*?(\r?)$', "DriverVer=$((Get-Date).ToUniversalTime().ToString('MM/dd/yyyy', [Globalization.CultureInfo]::InvariantCulture)),$($parts -join '.')`$1"
if ($Arch -eq 'arm64') { $inf = $inf.Replace('NTamd64', 'NTarm64') }
[IO.File]::WriteAllText("$Out\package\EstradeGamepad.inf", $inf)
$inf2cat = Get-ChildItem "$kits\bin" -Recurse -Filter inf2cat.exe | Sort-Object FullName | Select-Object -Last 1 -ExpandProperty FullName
& $inf2cat /driver:"$Out\package" /os:$(if ($Arch -eq 'x64') { '10_X64' } else { '10_VB_ARM64' })
if ($LASTEXITCODE) { throw 'The catalogue could not be made.' }
$verif = Get-ChildItem "$kits\Tools" -Recurse -Filter infverif.exe -ErrorAction SilentlyContinue | Where-Object FullName -match 'x64' | Sort-Object FullName | Select-Object -Last 1 -ExpandProperty FullName
if ($verif) { & $verif /v "$Out\package\EstradeGamepad.inf"; if ($LASTEXITCODE) { throw 'The INF is not valid.' } }
Copy-Item "$root\LICENSE", "$root\tools\driver.ps1" "$Out\package"
Get-ChildItem "$Out\package" | Format-Table Name, Length
