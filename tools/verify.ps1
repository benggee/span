$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
& (Join-Path $PSScriptRoot 'build.ps1')

$qtRoot = $env:QT_ROOT_DIR
$env:PATH = "$(Join-Path $env:QT_TOOLS_DIR 'mingw1310_64\bin');$(Join-Path $qtRoot 'bin');" + $env:PATH
$ctest = if ($env:CTEST_EXE) { $env:CTEST_EXE } else { (Get-Command ctest -ErrorAction Stop).Source }
& $ctest --test-dir (Join-Path $root 'build\debug') --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Tests failed with exit code $LASTEXITCODE" }

# Keep a copy outside the ignored build directory when the probe has produced a frame.
$probeImage = Join-Path $root 'build\debug\span-ui-probe.png'
if (Test-Path -LiteralPath $probeImage) {
    $outputDirectory = Join-Path $root 'artifacts\ui'
    New-Item -ItemType Directory -Path $outputDirectory -Force | Out-Null
    Copy-Item -LiteralPath $probeImage -Destination (Join-Path $outputDirectory 'current-ui.png') -Force
}