# Сборка litt.exe. Нужна Visual Studio с компонентом "Разработка классических приложений на C++".
# -Lab <папка>: пробная копия для проверок рядом с рабочим Litt (свои окна и мьютекс, без сочетаний клавиш и автозапуска).
param([string]$Lab = '')
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
if (-not $vs) { throw 'Visual Studio не найдена' }
$exe = if ($Lab) { New-Item -ItemType Directory -Force $Lab | Out-Null; Join-Path (Resolve-Path $Lab) 'litt.exe' } else { Join-Path $root 'litt.exe' }
if (Test-Path $exe) { & $exe --quit; Start-Sleep -Milliseconds 700 }
$obj = Join-Path $root $(if ($Lab) { 'build-lab' } else { 'build' })
$def = if ($Lab) { '/DLITT_LAB' } else { '' }
New-Item -ItemType Directory -Force $obj | Out-Null
$src = (Get-ChildItem "$root\src" -Recurse -Filter *.cpp | ForEach-Object { '"' + $_.FullName + '"' }) -join ' '
$libs = 'user32 gdi32 shell32 ole32 oleaut32 advapi32 comdlg32 shlwapi uuid runtimeobject windowscodecs d2d1 d3d11 dxgi dcomp dwrite dwmapi shcore wtsapi32 winhttp setupapi hid delayimp'.Split(' ') | ForEach-Object { "$_.lib" }
$bat = @"
@echo off
chcp 65001 >nul
set "PATH=%PATH%;${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "$obj"
rc /nologo /fo litt.res "$root\src\litt.rc" || exit /b 1
cl /nologo /std:c++20 /EHsc /O1 /GL /Gy /MT /MP /utf-8 /W3 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 $def $src litt.res /Fe"$exe" /link /LTCG /OPT:REF,ICF /SUBSYSTEM:WINDOWS /MANIFEST:NO /DELAYLOAD:winhttp.dll $($libs -join ' ') || exit /b 1
"@
$file = Join-Path $obj 'build.cmd'
[IO.File]::WriteAllText($file, $bat, (New-Object Text.UTF8Encoding $false))
cmd /c $file
if ($LASTEXITCODE) { throw 'Сборка не удалась, ошибки выше' }
"Готово: $exe ($([math]::Round((Get-Item $exe).Length / 1KB)) КБ)"
