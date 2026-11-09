[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [switch]$SkipFirmwareBuilds
)

$ErrorActionPreference = 'Stop'
$RepositoryRoot = Split-Path -Parent $PSScriptRoot

function Invoke-CheckedStep {
    param(
        [Parameter(Mandatory)][string]$Name,
        [Parameter(Mandatory)][scriptblock]$Action
    )

    Write-Host "`n== $Name ==" -ForegroundColor Cyan
    & $Action
    if ($LASTEXITCODE -ne 0) {
        throw "$Name failed with exit code $LASTEXITCODE."
    }
}

function Find-PlatformIO {
    $Command = Get-Command pio -ErrorAction SilentlyContinue
    if ($null -ne $Command) {
        return $Command.Source
    }

    $Candidate = Join-Path $env:USERPROFILE '.platformio\penv\Scripts\pio.exe'
    if (Test-Path -LiteralPath $Candidate) {
        return $Candidate
    }
    throw 'Cannot find PlatformIO. Install it or add pio to PATH.'
}

Push-Location $RepositoryRoot
try {
    Invoke-CheckedStep 'Shared CAN codec tests' {
        & (Join-Path $RepositoryRoot 'shared\protocol\protocol_tests\run_tests.ps1') `
            -Configuration $Configuration
    }
    Invoke-CheckedStep 'ESP32 controller tests' {
        & (Join-Path $RepositoryRoot 'main-esp32\controller_tests\run_tests.ps1') `
            -Configuration $Configuration
    }
    Invoke-CheckedStep 'STM32 hub tests' {
        & (Join-Path $RepositoryRoot 'hub-stm32g0\hub_tests\run_tests.ps1') `
            -Configuration $Configuration
    }
    Invoke-CheckedStep 'Four-hub system integration test' {
        & (Join-Path $RepositoryRoot 'integration_tests\run_tests.ps1') `
            -Configuration $Configuration
    }
    Invoke-CheckedStep 'Web telemetry decoder tests' {
        python -m unittest discover `
            -s (Join-Path $RepositoryRoot `
                'AMS---Breathing-Motion-Recording-System-APP\tests') -v
    }

    if (-not $SkipFirmwareBuilds) {
        $PlatformIO = Find-PlatformIO
        Invoke-CheckedStep 'STM32 hub firmware build' {
            & $PlatformIO run -d hub-stm32g0 -e breathtrack_hub_rev_a
        }
        Invoke-CheckedStep 'ESP32 safe firmware build (TWAI disabled)' {
            & $PlatformIO run -d main-esp32 -e esp32dev_phase1
        }
        Invoke-CheckedStep 'ESP32 CAN-enabled compile check' {
            & $PlatformIO run -d main-esp32 -e esp32dev_phase1_verified_compile
        }
        Invoke-CheckedStep 'ESP32 guarded Rev A hardware build' {
            & $PlatformIO run -d main-esp32 -e esp32dev_rev_a_hardware
        }
        Invoke-CheckedStep 'ESP32 one-hub web commissioning build' {
            & $PlatformIO run -d main-esp32 -e esp32dev_one_hub_web
        }
        Invoke-CheckedStep 'ESP32 three-hub OLED commissioning build' {
            & $PlatformIO run -d main-esp32 -e esp32dev_three_hub_display
        }
    }

    Write-Host "`nBreathTrack software validation passed." -ForegroundColor Green
} finally {
    Pop-Location
}
