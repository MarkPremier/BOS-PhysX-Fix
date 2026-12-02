#Requires -Version 5.1
[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory)]
    [string]$InstallRoot,

    [ValidateSet('Both', 'BetOnSoldier', 'BloodOfSahara')]
    [string]$Game = 'Both',

    [Parameter(Mandatory)]
    [ValidateRange(1, 16384)]
    [int]$Width,

    [Parameter(Mandatory)]
    [ValidateRange(1, 16384)]
    [int]$Height,

    [Parameter(Mandatory)]
    [ValidateRange(1, 1000)]
    [int]$RefreshRate
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $InstallRoot).ProviderPath

$configPaths = @()
if ($Game -in 'Both', 'BetOnSoldier') {
    $gameDir = Join-Path $root 'Bet on soldier'
    $configPaths += Join-Path $gameDir 'Mods\BoS\Settings\Video.cfg'
    $rootConfig = Join-Path $gameDir 'Settings\Video.cfg'
    if (Test-Path -LiteralPath $rootConfig -PathType Leaf) {
        $configPaths += $rootConfig
    }
}
if ($Game -in 'Both', 'BloodOfSahara') {
    $gameDir = Join-Path $root 'Blood of Sahara'
    $configPaths += Join-Path $gameDir 'Mods\Bos_AddOn1\Settings\Video.cfg'
}

if (Get-Process -Name BoS -ErrorAction SilentlyContinue) {
    throw 'Close the running Bet on Soldier game before changing its video settings.'
}

# Round-trip existing bytes, including older Windows encodings and line endings.
$encoding = [Text.Encoding]::GetEncoding(28591)
$settings = @{
    Fullscreen_Release = 'true'
    Width_Release = "$Width.000000"
    Height_Release = "$Height.000000"
    Refresh_Release = "$RefreshRate.000000"
}

$updates = foreach ($path in $configPaths) {
    $original = $encoding.GetString([IO.File]::ReadAllBytes($path))
    $updated = $original
    foreach ($key in $settings.Keys) {
        $pattern = "(?m)^(\xEF\xBB\xBF)?([ \t]*$key[ \t]*=[ \t]*)[^;\r\n]+;"
        if ([regex]::Matches($original, $pattern).Count -ne 1) {
            throw "Expected exactly one $key setting in $path"
        }
        $updated = [regex]::Replace($updated, $pattern, '${1}${2}' + $settings[$key] + ';')
    }
    if ($updated -cne $original) {
        [pscustomobject]@{ Path = $path; Contents = $updated }
    }
}

foreach ($update in $updates) {
    if ($PSCmdlet.ShouldProcess($update.Path, "Set fullscreen to $Width x $Height at $RefreshRate Hz")) {
        $backup = $update.Path + '.before-fullscreen'
        if (-not (Test-Path -LiteralPath $backup -PathType Leaf)) {
            [IO.File]::Copy($update.Path, $backup)
        }
        $directory = [IO.Path]::GetDirectoryName($update.Path)
        $temp = Join-Path $directory ([guid]::NewGuid().ToString() + '.tmp')
        try {
            [IO.File]::WriteAllBytes($temp, $encoding.GetBytes($update.Contents))
            [IO.File]::Replace($temp, $update.Path, [NullString]::Value)
        } finally {
            if (Test-Path -LiteralPath $temp -PathType Leaf) {
                [IO.File]::Delete($temp)
            }
        }
        Write-Output "Updated $($update.Path)"
    }
}
