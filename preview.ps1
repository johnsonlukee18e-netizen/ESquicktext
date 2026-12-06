# Renders the panel to obj\preview-*.bmp without EuroScope (uses your alias.txt).
# Run build.ps1 first (it downloads the SDK into sdk\). Needs EuroScope installed (the test exe
# imports EuroScopePlugInDll.dll).
param([string]$AliasFile = "C:\EPWW\EPWW\Alias\alias.txt", [string[]]$Open = @("DEL", "RAD"))
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$script = @"
call "$vs\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1
cl /nologo /std:c++17 /EHsc /MT /utf-8 /DQT_SELFTEST /D_CRT_SECURE_NO_WARNINGS /Isdk /Foobj\ src\QuickText.cpp ^
   /Feobj\selftest.exe /link sdk\EuroScopePlugInDll.lib user32.lib gdi32.lib gdiplus.lib || exit /b 1
"@
Set-Content obj\selftest.cmd $script -Encoding ascii
cmd /c obj\selftest.cmd
if ($LASTEXITCODE -ne 0) { Write-Error "selftest build failed" }
$env:PATH = "C:\Program Files (x86)\EuroScope;$env:PATH"   # selftest.exe imports EuroScopePlugInDll.dll
foreach ($g in $Open) {
    & .\obj\selftest.exe $AliasFile "obj\preview-$g.bmp" $g PL
}
