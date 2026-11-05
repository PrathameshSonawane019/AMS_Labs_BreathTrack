[CmdletBinding()]
param(
    [string]$ProgrammerCli =
        'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe',
    [string]$StatusFile =
        (Join-Path ([System.IO.Path]::GetTempPath()) 'BreathTrack-live-status.json'),
    [ValidateRange(2, 60)]
    [int]$IntervalSeconds = 5,
    [switch]$Once
)

$ErrorActionPreference = 'Continue'

if (-not (Test-Path -LiteralPath $ProgrammerCli)) {
    Write-Host "STM32CubeProgrammer was not found at:" -ForegroundColor Red
    Write-Host $ProgrammerCli -ForegroundColor Red
    Write-Host "Press Enter to close."
    [void](Read-Host)
    exit 1
}

while ($true) {
    $rawOutput = (& $ProgrammerCli -c port=SWD mode=HOTPLUG `
        -r32 0x2000319C 68 2>&1 | Out-String)
    $words = @()

    foreach ($memoryLine in [regex]::Matches(
            $rawOutput,
            '(?m)^0x[0-9A-Fa-f]{8}\s*:\s*((?:[0-9A-Fa-f]{8}\s*)+)$')) {
        foreach ($hexWord in [regex]::Matches(
                $memoryLine.Groups[1].Value,
                '[0-9A-Fa-f]{8}')) {
            $words += [Convert]::ToUInt32($hexWord.Value, 16)
        }
    }

    if (-not $Once) {
        Clear-Host
    }
    Write-Host 'BreathTrack live BNO085 monitor' -ForegroundColor Cyan
    Write-Host 'Keep PS0 open. PS1 must be bridged when the sensor powers up.'
    Write-Host "Debugger polling interval: $IntervalSeconds seconds."
    Write-Host 'Stop this monitor for final long-duration stability testing.'
    Write-Host 'Press Ctrl+C to stop.'
    Write-Host ''

    if ($words.Count -ge 16 -and $words[0] -eq 0x42544832) {
        $statusVersion = $words[1] -band 0xFFFF
        $statusSize = ($words[1] -shr 16) -band 0xFFFF
        $onlineMask = ($words[14] -shr 24) -band 0xFF
        $probeWord = if ($words.Count -ge 17 -and $statusSize -ge 68) {
            $words[16]
        } else {
            0
        }
        $probeDoneMask = ($probeWord -shr 24) -band 0xFF
        $sharedStatus = [ordered]@{
            updated = (Get-Date).ToString('o')
            connected = $true
            status_version = $statusVersion
            can_rx = $words[5]
            online_mask = $onlineMask
            j4_packets = $words[8]
            j5_packets = $words[9]
            j6_packets = $words[10]
            j4_errors = $words[11]
            j5_errors = $words[12]
            j6_errors = $words[13]
        }
        Write-Host ("Updated: {0:HH:mm:ss}    STM32: connected    CAN RX: {1}" -f `
                (Get-Date), $words[5]) -ForegroundColor Green
        Write-Host ("Debug status version: {0}" -f $statusVersion)
        Write-Host ''

        $connectors = @('J4', 'J5', 'J6')
        for ($port = 0; $port -lt 3; $port++) {
            $online = ($onlineMask -band (1 -shl $port)) -ne 0
            $onlineText = if ($online) { 'YES' } else { 'NO' }
            $probeDone = ($probeDoneMask -band (1 -shl $port)) -ne 0
            $probeResult = ($probeWord -shr (8 * $port)) -band 0xFF
            $modeText = if ($online) {
                'UART-SHTP'
            } elseif (-not $probeDone) {
                'not tested yet'
            } elseif ($probeResult -eq 0x4A -or $probeResult -eq 0x4B) {
                ('I2C application (ACK 0x{0:X2})' -f $probeResult)
            } elseif ($probeResult -eq 0x28 -or $probeResult -eq 0x29) {
                ('I2C bootloader (ACK 0x{0:X2})' -f $probeResult)
            } elseif ($probeResult -eq 0xFE) {
                'I2C bus stuck low'
            } elseif ($probeResult -eq 0xFF) {
                'no I2C response'
            } else {
                ('unknown diagnostic 0x{0:X2}' -f $probeResult)
            }
            $sharedStatus[('{0}_mode' -f $connectors[$port].ToLower())] =
                $modeText
            $colour = if ($online) { 'Green' } elseif ($words[11 + $port] -ne 0) {
                'Yellow'
            } else {
                'White'
            }

            Write-Host ("{0}: packets={1,-10} errors={2,-8} online={3}" -f `
                    $connectors[$port], $words[8 + $port],
                    $words[11 + $port], $onlineText) -ForegroundColor $colour
            Write-Host ("    detected mode: {0}" -f $modeText) `
                -ForegroundColor $colour
        }

        $sharedStatus | ConvertTo-Json | Set-Content -LiteralPath $StatusFile

        Write-Host ''
        Write-Host 'Success: packets increase continuously and online becomes YES.'
    } else {
        [ordered]@{
            updated = (Get-Date).ToString('o')
            connected = $false
        } | ConvertTo-Json | Set-Content -LiteralPath $StatusFile
        Write-Host ("Updated: {0:HH:mm:ss}" -f (Get-Date))
        Write-Host 'ST-LINK cannot read the hub. Retrying automatically...' `
            -ForegroundColor Red
        Write-Host 'Check hub power, ST-LINK cable, SWDIO, SWCLK, GND and VREF.'
    }

    if ($Once) {
        break
    }

    Start-Sleep -Seconds $IntervalSeconds
}
