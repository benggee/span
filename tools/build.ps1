$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$qtRoot = if ($env:QT_ROOT_DIR) { $env:QT_ROOT_DIR } else { 'D:\Qt\6.11.2\mingw_64' }
$qtTools = if ($env:QT_TOOLS_DIR) { $env:QT_TOOLS_DIR } else { 'D:\Qt\Tools' }
$mingwBin = Join-Path $qtTools 'mingw1310_64\bin'
$ninjaDir = Join-Path $qtTools 'Ninja'
$env:QT_ROOT_DIR = $qtRoot
$env:QT_TOOLS_DIR = $qtTools
$env:SPAN_CXX_COMPILER = (Join-Path $mingwBin 'g++.exe').Replace('\','/')
$env:SPAN_NINJA = (Join-Path $ninjaDir 'ninja.exe').Replace('\','/')
$env:PATH = "$mingwBin;$(Join-Path $qtRoot 'bin');$ninjaDir;" + $env:PATH
$cmake = if ($env:CMAKE_EXE) { $env:CMAKE_EXE } else { (Get-Command cmake -ErrorAction Stop).Source }

& $cmake --preset windows-mingw-debug --fresh
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE" }

& $cmake --build --preset windows-mingw-debug
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE" }
