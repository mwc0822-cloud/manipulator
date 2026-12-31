[CmdletBinding(SupportsShouldProcess)]
param(
    [string]$BuildDir = "build",
    [string]$Destination = "$env:COMMONPROGRAMFILES\VST3"
)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
$source=Join-Path $BuildDir "FormShift_artefacts/Release/VST3/FormShift.vst3"
if (-not (Test-Path $source -PathType Container)) { throw "Build FormShift first." }
$source=(Resolve-Path $source).Path
$destinationPath=[System.IO.Path]::GetFullPath($Destination)
$target=Join-Path $destinationPath "FormShift.vst3"
if (Test-Path $target) { throw "An existing FormShift.vst3 is present. Close Ableton, move the existing bundle elsewhere, and rerun." }
if ($PSCmdlet.ShouldProcess($target,"Install FormShift VST3 bundle")) {
    New-Item -ItemType Directory -Path $destinationPath -Force | Out-Null
    Copy-Item -LiteralPath $source -Destination $target -Recurse
    Write-Host "Installed: $target"
}
