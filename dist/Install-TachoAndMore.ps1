# Install-TachoAndMore.ps1 - ETS2 Tacho and More installer (v1.3.2)
#  1. Copies ets2_tacho_and_more.dll into the game's bin\win_x64\plugins folder (Steam installs are found automatically).
#  2. Asks whether to switch off the game's own fatigue system (Rest State + Mandatory Break) so the
#     mod's tachograph is the only rest system. Every profile's config.cfg is backed up first.
#
# Options (Install.bat runs it with none):
#   -DisableRest ask|yes|no   answer the rest question up front (default: ask)
#   -RestoreRest              put the in-game rest settings back the way they were, then stop
#   -SkipCopy                 don't copy the DLL (settings only)
#   -DocsPath <folder>        Documents folder to search (default: your real Documents, OneDrive-aware)
#   -SteamPath <folder>       Steam folder (default: read from the registry)
#   -NoPause                  don't wait for Enter at the end
[CmdletBinding()]
param(
    [ValidateSet('ask', 'yes', 'no')][string]$DisableRest = 'ask',
    [switch]$RestoreRest,
    [switch]$SkipCopy,
    [string]$DocsPath = '',
    [string]$SteamPath = '',
    [switch]$NoPause
)
$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------- helpers
function Stop-Installer([int]$code = 0) {
    if (-not $NoPause) { Write-Host ''; Read-Host 'Press Enter to close' | Out-Null }
    exit $code
}

function Read-YesNo([string]$question) {
    while ($true) {
        $a = (Read-Host "$question (Y/N)").Trim()
        if ($a -match '^(y|yes)$') { return $true }
        if ($a -match '^(n|no)$') { return $false }
        Write-Host '  Please type Y or N.'
    }
}

function Get-SteamRoot {
    if ($SteamPath) { return $SteamPath }
    $s = (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
    if (-not $s) { $s = (Get-ItemProperty -Path 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam' -Name InstallPath -ErrorAction SilentlyContinue).InstallPath }
    if ($s) { return ($s -replace '/', '\') }
    return $null
}

function Get-SteamLibraries([string]$steam) {
    $libs = @()
    if ($steam) {
        $libs += $steam
        $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
        if (Test-Path -LiteralPath $vdf) {
            $text = Get-Content -LiteralPath $vdf -Raw
            foreach ($m in [regex]::Matches($text, '"path"\s+"([^"]+)"')) { $libs += ($m.Groups[1].Value -replace '\\\\', '\') }
        }
    }
    return $libs | Select-Object -Unique
}

# Profile folders are the profile name hex-encoded (e.g. 4A6F6E = "Jon").
function ConvertFrom-ProfileHex([string]$hex) {
    if ($hex -notmatch '^([0-9A-Fa-f]{2})+$') { return $hex }
    try {
        $bytes = New-Object byte[] ($hex.Length / 2)
        for ($i = 0; $i -lt $bytes.Length; $i++) { $bytes[$i] = [Convert]::ToByte($hex.Substring($i * 2, 2), 16) }
        return [Text.Encoding]::UTF8.GetString($bytes)
    } catch { return $hex }
}

# Is this config variable part of the game's fatigue / rest system?
# Before 1.60 it was a single g_fatigue switch; 1.60 split it into Rest State and Mandatory Break,
# whose variable names SCS hasn't published - so match by the words in the name.
$script:RestWords = @('fatigue', 'rest', 'reststate', 'mandatory', 'break', 'breaks', 'sleep', 'sleeping', 'tiredness')
function Test-RestVarName([string]$name) {
    if ($name -notmatch '^g_') { return $false }
    if ($name -match 'fatigue') { return $true }
    foreach ($t in $name.Substring(2).ToLowerInvariant().Split('_')) {
        if ($script:RestWords -contains $t) { return $true }
    }
    return $false
}

$script:UsetRx = [regex]'(?m)^([ \t]*uset[ \t]+)(g_[A-Za-z0-9_]+)([ \t]+)"([^"\r\n]*)"'

# Switch every rest/fatigue variable that's on (non-zero integer) to "0". Pure: text in, text out.
function Convert-RestVars([string]$Text) {
    $sb = New-Object System.Text.StringBuilder
    $last = 0; $changes = @(); $found = @(); $skipped = @()
    foreach ($m in $script:UsetRx.Matches($Text)) {
        $name = $m.Groups[2].Value; $val = $m.Groups[4].Value
        if (-not (Test-RestVarName $name)) { continue }
        $found += $name
        if ($val -notmatch '^-?\d+$') { $skipped += "$name=$val"; continue }
        if ($val -match '^-?0+$') { continue }
        $g = $m.Groups[4]
        [void]$sb.Append($Text, $last, $g.Index - $last).Append('0')
        $last = $g.Index + $g.Length
        $changes += [pscustomobject]@{ Name = $name; Old = $val }
    }
    [void]$sb.Append($Text, $last, $Text.Length - $last)
    return [pscustomobject]@{ Text = $sb.ToString(); Changes = $changes; Found = $found; Skipped = $skipped }
}

# Put variables back to the values in $Orig (name -> value). Missing ones are appended.
function Restore-RestVars([string]$Text, [hashtable]$Orig) {
    $sb = New-Object System.Text.StringBuilder
    $last = 0; $done = @{}
    foreach ($m in $script:UsetRx.Matches($Text)) {
        $name = $m.Groups[2].Value
        if (-not $Orig.ContainsKey($name)) { continue }
        $g = $m.Groups[4]
        [void]$sb.Append($Text, $last, $g.Index - $last).Append($Orig[$name])
        $last = $g.Index + $g.Length
        $done[$name] = $true
    }
    [void]$sb.Append($Text, $last, $Text.Length - $last)
    $out = $sb.ToString()
    foreach ($k in $Orig.Keys) { if (-not $done.ContainsKey($k)) { $out = Add-UsetLine $out $k $Orig[$k] } }
    return $out
}

function Add-UsetLine([string]$Text, [string]$Name, [string]$Value) {
    $nl = if ($Text.Contains("`r`n")) { "`r`n" } else { "`n" }
    if ($Text.Length -gt 0 -and -not $Text.EndsWith("`n")) { $Text += $nl }
    return $Text + "uset $Name `"$Value`"" + $nl
}

function Read-ChangeLog([string]$path) {
    $h = @{}
    if (Test-Path -LiteralPath $path) {
        foreach ($line in [IO.File]::ReadAllLines($path)) {
            if ($line -match '^(g_[A-Za-z0-9_]+)=(.*)$') { $h[$Matches[1]] = $Matches[2] }
        }
    }
    return $h
}

function Write-TextNoBom([string]$path, [string]$text) {
    [IO.File]::WriteAllText($path, $text, (New-Object Text.UTF8Encoding($false)))
}

# Every profile config.cfg for ETS2 / ATS: local, Steam (steam_profiles) and Steam Cloud copies.
function Get-ProfileConfigs([string[]]$docsRoots, [string]$steam) {
    $games = @(
        @{ Name = 'Euro Truck Simulator 2'; App = '227300' },
        @{ Name = 'American Truck Simulator'; App = '270880' }
    )
    $list = @()
    foreach ($game in $games) {
        $dirs = @()
        foreach ($docs in $docsRoots) {
            foreach ($sub in 'profiles', 'steam_profiles') {
                $dirs += [pscustomobject]@{ Dir = (Join-Path (Join-Path $docs $game.Name) $sub); Where = $sub }
            }
        }
        if ($steam) {
            $ud = Join-Path $steam 'userdata'
            if (Test-Path -LiteralPath $ud) {
                foreach ($u in Get-ChildItem -LiteralPath $ud -Directory -ErrorAction SilentlyContinue) {
                    $dirs += [pscustomobject]@{ Dir = (Join-Path $u.FullName "$($game.App)\remote\profiles"); Where = 'Steam Cloud' }
                }
            }
        }
        foreach ($d in $dirs) {
            if (-not (Test-Path -LiteralPath $d.Dir)) { continue }
            foreach ($p in Get-ChildItem -LiteralPath $d.Dir -Directory -ErrorAction SilentlyContinue) {
                $cfg = Join-Path $p.FullName 'config.cfg'
                if (Test-Path -LiteralPath $cfg) {
                    $list += [pscustomobject]@{ Game = $game.Name; Where = $d.Where; Profile = (ConvertFrom-ProfileHex $p.Name); Path = $cfg }
                }
            }
        }
    }
    return $list | Sort-Object Path -Unique
}

function Wait-GameClosed {
    while ($true) {
        $running = Get-Process -Name 'eurotrucks2', 'amtrucks' -ErrorAction SilentlyContinue
        if (-not $running) { return $true }
        Write-Host ''
        Write-Host 'The game is running. It locks the plugin folder and rewrites its settings when it closes,' -ForegroundColor Yellow
        Write-Host 'so anything changed now would be lost.' -ForegroundColor Yellow
        $a = Read-Host 'Close the game, then press Enter (or type S to skip)'
        if ($a.Trim() -match '^[sS]') { return $false }
    }
}

function Get-DocsRoots {
    if ($DocsPath) { return @($DocsPath) }
    $roots = @([Environment]::GetFolderPath('MyDocuments'))      # follows OneDrive / folder redirection
    $plain = Join-Path $env:USERPROFILE 'Documents'
    if ((Test-Path -LiteralPath $plain) -and ($roots -notcontains $plain)) { $roots += $plain }
    return $roots | Where-Object { $_ } | Select-Object -Unique
}

# ---------------------------------------------------------------- in-game rest settings
function Disable-InGameRest([object[]]$configs) {
    if (-not $configs) {
        Write-Host '  No ETS2 / ATS profiles found. Start the game once and make a profile, then run Install.bat again,' -ForegroundColor Yellow
        Write-Host '  or switch off Rest State and Mandatory Break yourself in Options > Gameplay.' -ForegroundColor Yellow
        return
    }
    foreach ($c in $configs) {
        $label = "$($c.Game) - profile `"$($c.Profile)`" ($($c.Where))"
        try {
            $text = [IO.File]::ReadAllText($c.Path)
            $r = Convert-RestVars $text
            $newText = $r.Text
            $changes = @($r.Changes)
            $added = $false
            if (-not $r.Found) {
                $newText = Add-UsetLine $newText 'g_fatigue' '0'
                $changes += [pscustomobject]@{ Name = 'g_fatigue'; Old = '1' }
                $added = $true
            }
            if (-not $changes) {
                Write-Host "  $label : already off ($($r.Found -join ', '))" -ForegroundColor Green
                continue
            }
            $backup = "$($c.Path).runsheet-backup"
            if (-not (Test-Path -LiteralPath $backup)) { Copy-Item -LiteralPath $c.Path -Destination $backup }
            Write-TextNoBom $c.Path $newText
            # remember the original values so -RestoreRest can put them back (first value wins)
            $logPath = "$($c.Path).runsheet-changes"
            $log = Read-ChangeLog $logPath
            foreach ($ch in $changes) { if (-not $log.ContainsKey($ch.Name)) { $log[$ch.Name] = $ch.Old } }
            Write-TextNoBom $logPath ((($log.GetEnumerator() | Sort-Object Name | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join "`r`n") + "`r`n")
            if ($added) {
                Write-Host "  $label : no rest settings in this profile yet - added g_fatigue = 0" -ForegroundColor Yellow
            } else {
                Write-Host "  $label : switched off $((($changes | ForEach-Object { $_.Name }) -join ', '))" -ForegroundColor Green
            }
            foreach ($s in $r.Skipped) { Write-Host "      left alone (not an on/off value): $s" }
        } catch {
            Write-Host "  $label : could not update $($c.Path) - $($_.Exception.Message)" -ForegroundColor Red
        }
    }
    Write-Host ''
    Write-Host '  Backups: config.cfg.runsheet-backup next to each changed config.cfg.'
    Write-Host '  In game, check Options > Gameplay: Rest State and Mandatory Break should both be Off.'
    Write-Host '  SCS has not published the 1.60 setting names, so the installer matches them by name - if either'
    Write-Host '  is still On, switch it off there once and the game will keep it.'
    Write-Host '  To undo: run Restore-InGameRest.bat.'
}

function Restore-InGameRest([object[]]$configs) {
    $any = $false
    foreach ($c in $configs) {
        $logPath = "$($c.Path).runsheet-changes"
        $log = Read-ChangeLog $logPath
        if ($log.Count -eq 0) { continue }
        $any = $true
        $label = "$($c.Game) - profile `"$($c.Profile)`" ($($c.Where))"
        try {
            $text = [IO.File]::ReadAllText($c.Path)
            Write-TextNoBom $c.Path (Restore-RestVars $text $log)
            Remove-Item -LiteralPath $logPath
            Write-Host "  $label : restored $((($log.Keys | Sort-Object) -join ', '))" -ForegroundColor Green
        } catch {
            Write-Host "  $label : could not restore - $($_.Exception.Message)" -ForegroundColor Red
        }
    }
    if (-not $any) { Write-Host '  Nothing to restore - the installer has not changed any profile.' }
}

# ---------------------------------------------------------------- main
Write-Host 'ETS2 Tacho and More - installer v1.3.2' -ForegroundColor Cyan
Write-Host ''
$steam = Get-SteamRoot
$docsRoots = Get-DocsRoots

if ($RestoreRest) {
    if (-not (Wait-GameClosed)) { Write-Host 'Skipped - nothing changed.'; Stop-Installer 0 }
    Write-Host 'Restoring the in-game rest settings...'
    Restore-InGameRest (Get-ProfileConfigs $docsRoots $steam)
    Stop-Installer 0
}

$gameClosed = Wait-GameClosed

# 1. plugin DLL
if (-not $SkipCopy) {
    $dll = Join-Path $PSScriptRoot 'plugins\win_x64\ets2_tacho_and_more.dll'
    if (-not (Test-Path -LiteralPath $dll)) {
        Write-Host "Can't find plugins\win_x64\ets2_tacho_and_more.dll next to this script - extract the whole zip first." -ForegroundColor Red
        Stop-Installer 1
    }
    $targets = @()
    foreach ($lib in Get-SteamLibraries $steam) {
        foreach ($game in @('Euro Truck Simulator 2', 'American Truck Simulator')) {
            $bin = Join-Path $lib "steamapps\common\$game\bin\win_x64"
            if (Test-Path -LiteralPath $bin) { $targets += $bin }
        }
    }
    if ($targets.Count -eq 0) {
        Write-Host 'Could not find the game automatically.'
        $manual = Read-Host 'Paste the game install folder (the one that contains "bin")'
        $bin = Join-Path $manual.Trim().Trim('"') 'bin\win_x64'
        if (-not (Test-Path -LiteralPath $bin)) {
            Write-Host 'There is no bin\win_x64 folder under that path.' -ForegroundColor Red
            Stop-Installer 1
        }
        $targets += $bin
    }
    foreach ($bin in $targets) {
        $plugins = Join-Path $bin 'plugins'
        try {
            New-Item -ItemType Directory -Force -Path $plugins | Out-Null
            $old = Join-Path $plugins 'ets2_runsheet.dll'  # the plugin's old name - two copies would both run
            if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Force; Write-Host "Removed the old plugin: $old" }
            Copy-Item -LiteralPath $dll -Destination $plugins -Force
            Write-Host "Installed: $plugins\ets2_tacho_and_more.dll" -ForegroundColor Green
        } catch {
            Write-Host "Could not write to $plugins - close the game, or right-click Install.bat and Run as administrator." -ForegroundColor Red
        }
    }
}

# 2. in-game Rest State / Mandatory Break
Write-Host ''
Write-Host 'In-game rest (Rest State and Mandatory Break)' -ForegroundColor Cyan
Write-Host 'The game has its own fatigue system (sleep/tiredness and forced breaks). It knows nothing about'
Write-Host "the ETS2 Tacho and More tachograph, so the two will disagree about when you've rested."
$answer = switch ($DisableRest) { 'yes' { $true } 'no' { $false } default { Read-YesNo 'Disable the in-game Rest State and Mandatory Break settings so the mod handles rest?' } }

if ($answer) {
    if (-not $gameClosed) { $gameClosed = Wait-GameClosed }
    if (-not $gameClosed) {
        Write-Host '  Skipped - the game is still running. Run Install.bat again with the game closed,' -ForegroundColor Yellow
        Write-Host '  or switch them off yourself in Options > Gameplay.' -ForegroundColor Yellow
    } else {
        Disable-InGameRest (Get-ProfileConfigs $docsRoots $steam)
    }
} else {
    Write-Host ''
    Write-Host '  OK - the game settings are left as they are.' -ForegroundColor Yellow
    Write-Host '  Note: the in-game rest feature will NOT sync with the mod''s rest. The game''s tiredness and break' -ForegroundColor Yellow
    Write-Host '  timers run separately from the tachograph, so the game''s break warnings won''t match the mod''s' -ForegroundColor Yellow
    Write-Host '  4h30 timer. Set Rest on the tachograph yourself (Tacho tab, Stream Deck or your Break/Rest hotkey).' -ForegroundColor Yellow
    Write-Host '  You can switch the game settings off later in Options > Gameplay, or run Install.bat again.' -ForegroundColor Yellow
}

Write-Host ''
Write-Host 'Start the game, click OK on the "advanced SDK features" notice - the run sheet opens by itself.'
Write-Host 'To open your sheets without the game, run "ETS2 Tacho and More Launcher.exe" from this folder.'
Stop-Installer 0
