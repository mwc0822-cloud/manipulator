[CmdletBinding()]
param(
    [string]$BuildDir = "build",
    [string]$JuceSource = "",
    [switch]$DSPOnly,
    [switch]$SkipTests
)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
function Run-CMake {
    & cmake @args
    if ($LASTEXITCODE -ne 0) { throw "CMake failed ($LASTEXITCODE)" }
}
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "Install Visual Studio 2022 Build Tools with Desktop development with C++ and CMake, or install CMake and reopen PowerShell."
}
$buildPlugin = if ($DSPOnly) { "OFF" } else { "ON" }
$buildTests = if ($SkipTests) { "OFF" } else { "ON" }
$config = @("-S", ".", "-B", $BuildDir, "-G", "Visual Studio 17 2022", "-A", "x64",
            "-DFORMSHIFT_BUILD_PLUGIN=$buildPlugin", "-DFORMSHIFT_BUILD_TESTS=$buildTests")
if ($JuceSource) { $config += "-DJUCE_SOURCE_DIR=$((Resolve-Path $JuceSource).Path)" }
Run-CMake @config
Run-CMake --build $BuildDir --config Release --parallel
if (-not $SkipTests) {
    & ctest --test-dir $BuildDir -C Release --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "DSP tests failed ($LASTEXITCODE)" }
}
if (-not $DSPOnly) {
    $artifact = Join-Path $BuildDir "FormShift_artefacts/Release/VST3/FormShift.vst3"
    if (-not (Test-Path $artifact)) { throw "Expected VST3 bundle not found: $artifact" }
    Write-Host "VST3 bundle: $((Resolve-Path $artifact).Path)" -ForegroundColor Green
    Write-Host "Copy the entire FormShift.vst3 bundle (not just the inner binary) into your VST3 folder."
}
