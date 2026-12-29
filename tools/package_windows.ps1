$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$qtRoot = if ($env:QT_ROOT_DIR) { $env:QT_ROOT_DIR } else { 'D:\Qt\6.11.2\mingw_64' }
$qtTools = if ($env:QT_TOOLS_DIR) { $env:QT_TOOLS_DIR } else { 'D:\Qt\Tools' }
$mingwBin = Join-Path $qtTools 'mingw1310_64\bin'
$ninjaDir = Join-Path $qtTools 'Ninja'
$nsisDir = 'C:\Program Files (x86)\NSIS'
$env:PATH = "$mingwBin;$(Join-Path $qtRoot 'bin');$ninjaDir;$nsisDir;" + $env:PATH
$cmake = if ($env:CMAKE_EXE) { $env:CMAKE_EXE } else { (Get-Command cmake -ErrorAction Stop).Source }
$cpack = if ($env:CPACK_EXE) { $env:CPACK_EXE } else { (Get-Command cpack -ErrorAction Stop).Source }
$ctest = if ($env:CTEST_EXE) { $env:CTEST_EXE } else { (Get-Command ctest -ErrorAction Stop).Source }
$buildDir = Join-Path $root 'build\release'
$distDir = Join-Path $root 'dist'
$cxx = (Join-Path $mingwBin 'g++.exe').Replace('\', '/')
$ninja = (Join-Path $ninjaDir 'ninja.exe').Replace('\', '/')

& $cmake -S $root -B $buildDir -G Ninja `
    -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_PREFIX_PATH=$qtRoot" `
    "-DCMAKE_CXX_COMPILER=$cxx" `
    "-DCMAKE_MAKE_PROGRAM=$ninja" `
    -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) { throw "Release configure failed with exit code $LASTEXITCODE" }

& $cmake --build $buildDir --parallel
if ($LASTEXITCODE -ne 0) { throw "Release build failed with exit code $LASTEXITCODE" }

& $ctest --test-dir $buildDir -R span_core_tests --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Release core tests failed with exit code $LASTEXITCODE" }

New-Item -ItemType Directory -Path $distDir -Force | Out-Null
& $cpack --config (Join-Path $buildDir 'CPackConfig.cmake') -G NSIS -C Release -B $distDir
if ($LASTEXITCODE -ne 0) { throw "NSIS packaging failed with exit code $LASTEXITCODE" }

Get-ChildItem -LiteralPath $distDir -Filter 'span-*-windows-x64-setup.exe' | Select-Object FullName, Length
