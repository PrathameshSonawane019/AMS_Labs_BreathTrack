[CmdletBinding()]
param(
    [string]$OutputRoot,
    [switch]$SkipValidation
)

$ErrorActionPreference = 'Stop'
$RepositoryRoot = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($OutputRoot)) {
    $OutputRoot = Join-Path $RepositoryRoot 'artifacts\firmware'
}

if (-not $SkipValidation) {
    & (Join-Path $PSScriptRoot 'validate-firmware.ps1')
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}

$Commit = (& git -C $RepositoryRoot rev-parse --short HEAD).Trim()
if ($LASTEXITCODE -ne 0) {
    throw 'Cannot determine the Git commit for the package manifest.'
}
$Dirty = [bool](& git -C $RepositoryRoot status --porcelain)
$Stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$PackageName = "BreathTrack-$Stamp-$Commit"
$PackageDirectory = Join-Path $OutputRoot $PackageName

$HubDirectory = Join-Path $PackageDirectory 'stm32-hub'
$EspSafeDirectory = Join-Path $PackageDirectory 'esp32-safe-can-disabled'
$EspHardwareDirectory = Join-Path $PackageDirectory 'esp32-rev-a-hardware-candidate'
$DocumentationDirectory = Join-Path $PackageDirectory 'docs'
$TestResultsDocumentationDirectory = Join-Path $DocumentationDirectory 'test-results'

@($HubDirectory, $EspSafeDirectory, $EspHardwareDirectory,
  $DocumentationDirectory, $TestResultsDocumentationDirectory) | ForEach-Object {
    New-Item -ItemType Directory -Path $_ -Force | Out-Null
}

function Copy-RequiredArtifact {
    param(
        [Parameter(Mandatory)][string]$Source,
        [Parameter(Mandatory)][string]$Destination
    )

    if (-not (Test-Path -LiteralPath $Source)) {
        throw "Required build artifact is missing: $Source"
    }
    Copy-Item -LiteralPath $Source -Destination $Destination
}

$HubBuild = Join-Path $RepositoryRoot 'hub-stm32g0\.pio\build\breathtrack_hub_rev_a'
Copy-RequiredArtifact (Join-Path $HubBuild 'firmware.bin') $HubDirectory
Copy-RequiredArtifact (Join-Path $HubBuild 'firmware.elf') $HubDirectory

$EspSafeBuild = Join-Path $RepositoryRoot 'main-esp32\.pio\build\esp32dev_phase1'
$EspHardwareBuild = Join-Path $RepositoryRoot 'main-esp32\.pio\build\esp32dev_rev_a_hardware'
foreach ($FileName in @('bootloader.bin', 'partitions.bin', 'firmware.bin', 'firmware.elf')) {
    Copy-RequiredArtifact (Join-Path $EspSafeBuild $FileName) $EspSafeDirectory
    Copy-RequiredArtifact (Join-Path $EspHardwareBuild $FileName) $EspHardwareDirectory
}

Copy-RequiredArtifact (Join-Path $RepositoryRoot 'docs\can-protocol.md') $DocumentationDirectory
Copy-RequiredArtifact (Join-Path $RepositoryRoot 'docs\evening-bring-up-checklist.md') $DocumentationDirectory
Copy-RequiredArtifact (Join-Path $RepositoryRoot 'docs\home-test-handoff.md') $DocumentationDirectory
Copy-RequiredArtifact (Join-Path $RepositoryRoot 'docs\hardware-pin-map.md') $DocumentationDirectory
Copy-RequiredArtifact (Join-Path $RepositoryRoot 'docs\test-results\README.md') $TestResultsDocumentationDirectory
Copy-RequiredArtifact (Join-Path $RepositoryRoot 'docs\test-results\bring-up-template.md') $TestResultsDocumentationDirectory

$WarningPath = Join-Path $EspHardwareDirectory 'READ-BEFORE-FLASHING.txt'
@'
This image enables TWAI on provisional ESP32 GPIO25/GPIO26.
Do not flash it until continuity from carrier CAN_TX/CAN_RX to those exact
module pins has been measured. Use the guarded PlatformIO upload procedure in
docs/evening-bring-up-checklist.md; do not bypass that gate with esptool.
'@ | Set-Content -LiteralPath $WarningPath -Encoding utf8

$Files = Get-ChildItem -Path $PackageDirectory -File -Recurse | ForEach-Object {
    $RelativePath = $_.FullName.Substring($PackageDirectory.Length + 1)
    [ordered]@{
        path = $RelativePath
        sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        bytes = $_.Length
    }
}

$Manifest = [ordered]@{
    product = 'BreathTrack Rev A firmware'
    generated_utc = (Get-Date).ToUniversalTime().ToString('o')
    git_commit = $Commit
    git_worktree_dirty = $Dirty
    hardware_gates = @(
        'Verify ESP32 carrier continuity to GPIO25/GPIO26 before CAN-enabled upload.',
        'Measure and enter all three BNO085 mounting transforms before release-valid recording.',
        'Keep the watchdog disabled until worst-case hardware loop timing is measured.'
    )
    images = [ordered]@{
        stm32_hub = 'stm32-hub/firmware.bin'
        esp32_safe_can_disabled = 'esp32-safe-can-disabled/firmware.bin'
        esp32_rev_a_hardware_candidate = 'esp32-rev-a-hardware-candidate/firmware.bin'
    }
    files = @($Files)
}

$ManifestPath = Join-Path $PackageDirectory 'manifest.json'
$Manifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $ManifestPath -Encoding utf8

$ZipPath = "$PackageDirectory.zip"
Compress-Archive -Path (Join-Path $PackageDirectory '*') -DestinationPath $ZipPath

Write-Host "Firmware package: $PackageDirectory" -ForegroundColor Green
Write-Host "Firmware archive: $ZipPath" -ForegroundColor Green
