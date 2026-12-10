param([string]$BuildDirectory = (Join-Path $PSScriptRoot '..\build'), [string]$OutputName = 'SCAS.exe')
$ErrorActionPreference = 'Stop'
$sourceDirectory = $PSScriptRoot
$buildPath = [IO.Path]::GetFullPath($BuildDirectory)
$outputPath = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot ('..\' + $OutputName)))
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio C++ Build Tools are required.' }
$vsPath = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw 'MSVC x64 tools were not found.' }
$devCmd = Join-Path $vsPath 'Common7\Tools\VsDevCmd.bat'
New-Item -ItemType Directory -Force -Path $buildPath | Out-Null
$ui = [IO.File]::ReadAllText((Join-Path $sourceDirectory 'ui.html'))
$tokens = [IO.File]::ReadAllText((Join-Path $sourceDirectory 'tokens.css'))
$styles = [IO.File]::ReadAllText((Join-Path $sourceDirectory 'app.css'))
$script = [IO.File]::ReadAllText((Join-Path $sourceDirectory 'app.js'))
$ui = $ui.Replace('{{TOKENS}}', $tokens)
$ui = $ui.Replace('{{STYLES}}', $styles).Replace('{{SCRIPT}}', $script)
$ui = [regex]::Replace($ui, '\{\{ASSET:([^}]+)\}\}', {
    param($match)
    $assetFile = Join-Path (Join-Path $sourceDirectory 'assets') $match.Groups[1].Value
    $extension = [IO.Path]::GetExtension($assetFile)
    $mime = switch ($extension) { '.svg' { 'image/svg+xml' }; '.woff2' { 'font/woff2' }; '.png' { 'image/png' }; default { throw "Unknown asset type: $extension" } }
    'data:' + $mime + ';base64,' + [Convert]::ToBase64String([IO.File]::ReadAllBytes($assetFile))
})
if ($ui.Contains('{{')) { throw 'Unresolved embedded UI resource.' }
[IO.File]::WriteAllText((Join-Path $buildPath 'ui.bundle.html'), $ui, [Text.UTF8Encoding]::new($false))
& python (Join-Path $sourceDirectory 'package-runtime.py') $buildPath
if ($LASTEXITCODE -ne 0) { throw 'Embedded runtime packaging failed.' }
$batchPath = Join-Path $buildPath 'compile.cmd'
$batch = @"
@echo off
call "$devCmd" -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
cd /d "$sourceDirectory"
rc /nologo /i "$buildPath" /fo "$buildPath\app.res" app.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c++20 /utf-8 /EHsc /W4 /WX /O1 /GL /Gy /Gw /MT /external:I "vendor" /external:W0 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /Fo"$buildPath\main.obj" /Fe"$outputPath" main.cpp "$buildPath\app.res" vendor\WebView2LoaderStatic.lib /link /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS /MACHINE:X64 /MANIFEST:NO user32.lib gdi32.lib shell32.lib ole32.lib oleaut32.lib comctl32.lib gdiplus.lib shlwapi.lib version.lib advapi32.lib dwmapi.lib crypt32.lib wbemuuid.lib
if errorlevel 1 exit /b 1
"@
[IO.File]::WriteAllText($batchPath, $batch, [Text.Encoding]::Default)
& $env:ComSpec /d /c "call `"$batchPath`""
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)." }
Get-Item -LiteralPath $outputPath | Select-Object FullName,Length
