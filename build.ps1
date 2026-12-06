# Builds out\QuickText.dll (32-bit, like EuroScope) with MSVC.
#
# Needs Visual Studio (Build Tools) with C++ x86 tools. The EuroScope SDK (header + import
# library) is downloaded once into sdk\ from a pinned commit of a public plugin repository
# and checked against SHA-256 hashes.
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$sdkCommit = "813f6fdefd6427e3137732e862c3ebbff3094c0b"   # kusterjs/CCAMS
$sdkFiles = @{
    "EuroScopePlugIn.h"      = "F886097D30724A4F0E624715BB8A6F210764E0E1D26A2CCDF53CBB841A8E0B1D"
    "EuroScopePlugInDll.lib" = "47871D1B39A2CDCB7A8819887F3D772B9BD65DB0548A428D9F79DF74F9C17B32"
}
New-Item -ItemType Directory -Force sdk, out, obj | Out-Null
foreach ($name in $sdkFiles.Keys) {
    $path = "sdk\$name"
    if (-not (Test-Path $path)) {
        Write-Host "Downloading $name ..."
        Invoke-WebRequest -UseBasicParsing -OutFile $path `
            -Uri "https://raw.githubusercontent.com/kusterjs/CCAMS/$sdkCommit/lib/$name"
    }
    if ((Get-FileHash $path -Algorithm SHA256).Hash -ne $sdkFiles[$name]) {
        Remove-Item $path
        Write-Error "$name has an unexpected SHA-256 - deleted, run the build again."
    }
}

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { Write-Error "Visual Studio not found (vswhere.exe missing)." }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { Write-Error "MSVC C++ tools are not installed." }

$script = @"
call "$vs\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1
rc /nologo /fo obj\QuickText.res QuickText.rc || exit /b 1
cl /nologo /std:c++17 /O2 /EHsc /MT /W4 /utf-8 /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /Isdk /Foobj\ ^
   QuickText.cpp /LD /Feout\QuickText.dll ^
   /link obj\QuickText.res sdk\EuroScopePlugInDll.lib user32.lib gdi32.lib gdiplus.lib || exit /b 1
"@
Set-Content obj\build.cmd $script -Encoding ascii
cmd /c obj\build.cmd
if ($LASTEXITCODE -ne 0) { Write-Error "Build failed" }
Write-Host "Done: out\QuickText.dll"
