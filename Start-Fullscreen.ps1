#Requires -Version 5.1
[CmdletBinding(DefaultParameterSetName='Launch')]
param(
    [Parameter(Mandatory, ParameterSetName='Launch')]
    [string]$InstallRoot,

    [Parameter(Mandatory, ParameterSetName='Launch')]
    [ValidateSet('BetOnSoldier', 'BloodOfSahara')]
    [string]$Game,

    [Parameter(Mandatory, ParameterSetName='Launch')]
    [ValidateRange(1, 16384)]
    [int]$Width,

    [Parameter(Mandatory, ParameterSetName='Launch')]
    [ValidateRange(1, 16384)]
    [int]$Height,

    [Parameter(ParameterSetName='Launch')]
    [ValidateRange(1, 1000)]
    [int]$RefreshRate,

    [Parameter(ParameterSetName='Launch')]
    [switch]$ShowErrorDialog,

    [Parameter(Mandatory, ParameterSetName='List')]
    [switch]$ListModes
)

$ErrorActionPreference = 'Stop'

if (-not ('BosDisplayModes' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class BosDisplayModes {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    public struct Mode {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string deviceName;
        public ushort spec, driver, size, extra;
        public uint fields;
        public int x, y;
        public uint orientation, fixedOutput;
        public short color, duplex, yResolution, ttOption, collate;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string form;
        public ushort logPixels;
        public uint bpp, width, height, flags, frequency, icmMethod, icmIntent, mediaType, ditherType, reserved1, reserved2, panningWidth, panningHeight;
    }
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern bool EnumDisplaySettings(string device, int number, ref Mode mode);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern int ChangeDisplaySettings(ref Mode mode, uint flags);
    public static Mode Current() {
        var mode = Empty();
        if (!EnumDisplaySettings(null, -1, ref mode))
            throw new InvalidOperationException("Could not read the primary display mode.");
        return mode;
    }
    public static Mode[] Available(uint depth) {
        var list = new System.Collections.Generic.List<Mode>();
        for (int i = 0; ; ++i) {
            var mode = Empty();
            if (!EnumDisplaySettings(null, i, ref mode)) break;
            if (mode.bpp == depth) list.Add(mode);
        }
        return list.ToArray();
    }
    public static void Apply(Mode mode) {
        int result = ChangeDisplaySettings(ref mode, 0);
        if (result != 0)
            throw new InvalidOperationException("Windows rejected the display mode (code " + result + ").");
    }
    private static Mode Empty() { var mode = new Mode(); mode.size = (ushort)Marshal.SizeOf(typeof(Mode)); return mode; }
}
'@
}

function Start-BosGame {
    $root = (Resolve-Path -LiteralPath $InstallRoot).ProviderPath
    if ($Game -eq 'BetOnSoldier') {
        $gameDir = Join-Path $root 'Bet on soldier'
        $configPaths = @(Join-Path $gameDir 'Mods\BoS\Settings\Video.cfg')
        $rootConfig = Join-Path $gameDir 'Settings\Video.cfg'
        if (Test-Path -LiteralPath $rootConfig -PathType Leaf) { $configPaths += $rootConfig }
    } else {
        $gameDir = Join-Path $root 'Blood of Sahara'
        $configPaths = @(Join-Path $gameDir 'Mods\Bos_AddOn1\Settings\Video.cfg')
    }
    $exe = (Resolve-Path -LiteralPath (Join-Path $gameDir 'BoS.exe')).ProviderPath
    if (Get-Process -Name BoS -ErrorAction SilentlyContinue) {
        throw 'Close the running Bet on Soldier game before launching another fullscreen session.'
    }

    $previous = [BosDisplayModes]::Current()
    $candidates = [BosDisplayModes]::Available($previous.bpp) | Where-Object {
        $_.width -eq $Width -and $_.height -eq $Height -and
            ($RefreshRate -eq 0 -or $_.frequency -eq $RefreshRate)
    }
    $target = $candidates | Sort-Object { [Math]::Abs([int]$_.frequency - [int]$previous.frequency) }, frequency |
        Select-Object -First 1
    if ($null -eq $target) {
        throw 'The primary display does not report that mode. Run this script with -ListModes for supported values.'
    }

    $encoding = [Text.Encoding]::GetEncoding(28591)
    $pattern = [regex]'(?m)^(?<Bom>\xEF\xBB\xBF)?(?<Setting>[ \t]*(?<Name>Fullscreen_Release|Width_Release|Height_Release|Refresh_Release)[ \t]*=[^;\r\n]*;)'
    $snapshots = foreach ($path in $configPaths) {
        $before = $encoding.GetString([IO.File]::ReadAllBytes($path))
        $fields = @{}
        foreach ($match in $pattern.Matches($before)) {
            $fields.Add($match.Groups['Name'].Value, $match.Groups['Setting'].Value)
        }
        if ($fields.Count -ne 4) { throw "Missing fullscreen settings in $path" }
        [pscustomobject]@{ Path = $path; Fields = $fields; Before = $before }
    }

    $modeChanged = $false
    $compatibility = $env:__COMPAT_LAYER
    try {
        $settings = @{
            InstallRoot = $root
            Game = $Game
            Width = $Width
            Height = $Height
            RefreshRate = $target.frequency
        }
        & (Join-Path $PSScriptRoot 'Set-Fullscreen.ps1') @settings | Out-Null
        if ($previous.width -ne $Width -or $previous.height -ne $Height -or $previous.frequency -ne $target.frequency) {
            [BosDisplayModes]::Apply($target)
            $modeChanged = $true
            Start-Sleep -Milliseconds 1500
            $current = [BosDisplayModes]::Current()
            if ($current.width -ne $Width -or $current.height -ne $Height -or $current.frequency -ne $target.frequency) {
                throw 'Windows did not switch to the requested display mode.'
            }
        }

        # Avoid Windows fullscreen optimizations during Direct3D 9 startup.
        if ($compatibility -notmatch '(?i)(?:^|\s)DisableDXMaximizedWindowedMode(?:\s|$)') {
            $env:__COMPAT_LAYER = "$compatibility DisableDXMaximizedWindowedMode".Trim()
        }
        Write-Verbose "Launching $Game in fullscreen at $Width x $Height, $($target.frequency) Hz."
        $gameProcess = Start-Process -FilePath $exe -WorkingDirectory $gameDir -PassThru
        $gameProcess.WaitForExit()
        if ($gameProcess.ExitCode -ne 0) {
            throw "$Game exited with code $($gameProcess.ExitCode) in $Width x $Height fullscreen."
        }
    } finally {
        $env:__COMPAT_LAYER = $compatibility
        try {
            if ($modeChanged) { [BosDisplayModes]::Apply($previous) }
        } finally {
            foreach ($snapshot in $snapshots) {
                $after = $encoding.GetString([IO.File]::ReadAllBytes($snapshot.Path))
                $restored = $snapshot.Before
                $present = @($pattern.Matches($after) | ForEach-Object { $_.Groups['Name'].Value } | Select-Object -Unique)
                if ($present.Count -eq 4) {
                    $restored = $pattern.Replace($after, {
                        param($match)
                        $match.Groups['Bom'].Value + $snapshot.Fields[$match.Groups['Name'].Value]
                    })
                }
                if ($restored -cne $after) {
                    [IO.File]::WriteAllBytes($snapshot.Path, $encoding.GetBytes($restored))
                }
            }
        }
    }
}

if ($ListModes) {
    [BosDisplayModes]::Available([BosDisplayModes]::Current().bpp) |
        Select-Object @{Name='Width'; Expression={$_.width}}, @{Name='Height'; Expression={$_.height}},
            @{Name='RefreshRate'; Expression={$_.frequency}} |
        Sort-Object Width, Height, RefreshRate -Unique
    return
}

$mutex = [Threading.Mutex]::new($false, 'Local\BosFullscreenLauncher')
$locked = $false
try {
    try { $locked = $mutex.WaitOne(0) }
    catch [Threading.AbandonedMutexException] { $locked = $true }
    if (-not $locked) { throw 'A fullscreen session is already running.' }
    Start-BosGame
} catch {
    if ($ShowErrorDialog) {
        Add-Type -AssemblyName System.Windows.Forms
        [void][Windows.Forms.MessageBox]::Show($_.Exception.Message, 'Bet on Soldier fullscreen')
    }
    throw
} finally {
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
