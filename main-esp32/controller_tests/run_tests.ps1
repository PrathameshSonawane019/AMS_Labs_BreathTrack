[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
$TestDirectory = $PSScriptRoot

function Find-VisualStudioRoot {
    $VsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $VsWhere)) {
        return $null
    }

    $Installation = & $VsWhere -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -property installationPath
    if (($LASTEXITCODE -eq 0) -and $Installation) {
        return ($Installation | Select-Object -First 1)
    }
    return $null
}

$VisualStudioRoot = Find-VisualStudioRoot

function Find-CMakeTool {
    param([Parameter(Mandatory)][string]$Name)

    $Command = Get-Command $Name -ErrorAction SilentlyContinue
    if ($null -ne $Command) {
        return $Command.Source
    }
    if ($VisualStudioRoot) {
        $ToolDirectory = Join-Path $VisualStudioRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
        $Candidate = Join-Path $ToolDirectory "$Name.exe"
        if (Test-Path -LiteralPath $Candidate) {
            return $Candidate
        }
    }
    throw "Cannot find $Name. Install CMake or add it to PATH."
}

$CMake = Find-CMakeTool -Name 'cmake'
$CTest = Find-CMakeTool -Name 'ctest'
$VisualStudioDevCommand = if ($VisualStudioRoot) {
    Join-Path $VisualStudioRoot 'Common7\Tools\VsDevCmd.bat'
} else { $null }
$VisualStudioNinja = if ($VisualStudioRoot) {
    Join-Path $VisualStudioRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
} else { $null }
$BuildDirectory = Join-Path $TestDirectory '.build'

if ($VisualStudioDevCommand -and $VisualStudioNinja -and
    (Test-Path -LiteralPath $VisualStudioDevCommand) -and
    (Test-Path -LiteralPath $VisualStudioNinja)) {
    $ConfigureCommand = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && "{1}" -S "{2}" -B "{3}" -G Ninja -DCMAKE_MAKE_PROGRAM="{4}" -DCMAKE_BUILD_TYPE="{5}"' -f
        $VisualStudioDevCommand, $CMake, $TestDirectory, $BuildDirectory, $VisualStudioNinja, $Configuration
    & $env:ComSpec /d /s /c $ConfigureCommand
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }

    $BuildCommand = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && "{1}" --build "{2}"' -f
        $VisualStudioDevCommand, $CMake, $BuildDirectory
    & $env:ComSpec /d /s /c $BuildCommand
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
} else {
    & $CMake -S $TestDirectory -B $BuildDirectory -DCMAKE_BUILD_TYPE=$Configuration
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
    & $CMake --build $BuildDirectory --config $Configuration
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}

& $CTest --test-dir $BuildDirectory --build-config $Configuration --output-on-failure
exit $LASTEXITCODE
