$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
& (Join-Path $PSScriptRoot 'build.ps1')

$qtRoot = $env:QT_ROOT_DIR
$env:PATH = "$(Join-Path $env:QT_TOOLS_DIR 'mingw1310_64\bin');$(Join-Path $qtRoot 'bin');" + $env:PATH
$ctest = if ($env:CTEST_EXE) { $env:CTEST_EXE } else { (Get-Command ctest -ErrorAction Stop).Source }
& $ctest --test-dir (Join-Path $root 'build\debug') --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Tests failed with exit code $LASTEXITCODE" }

# Keep copies outside the ignored build directory when the probe has produced frames.
$probeFrames = @{
    'span-ui-probe.png' = 'current-ui.png'
    'span-ui-probe-fullscreen.png' = 'current-ui-fullscreen.png'
    'span-ui-probe-compact.png' = 'current-ui-compact.png'
    'span-ui-probe-hover-window-mode.png' = 'current-ui-hover-window-mode.png'
    'span-ui-probe-hover-sidebar.png' = 'current-ui-hover-sidebar.png'
    'span-ui-probe-hover-sidebar-closed.png' = 'current-ui-hover-sidebar-closed.png'
}
$outputDirectory = Join-Path $root 'artifacts\ui'
foreach ($sourceName in $probeFrames.Keys) {
    $probeImage = Join-Path $root (Join-Path 'build\debug' $sourceName)
    if (Test-Path -LiteralPath $probeImage) {
        New-Item -ItemType Directory -Path $outputDirectory -Force | Out-Null
        Copy-Item -LiteralPath $probeImage -Destination (Join-Path $outputDirectory $probeFrames[$sourceName]) -Force
    }
}