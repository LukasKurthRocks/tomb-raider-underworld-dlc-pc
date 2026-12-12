<#
.SYNOPSIS
    trudlcport converter for players, version 0.1: read-only pre-check of tools, game, DLC files and disk space.

.DESCRIPTION
    Working name, the converter frame is not final. Version 0.1 only checks and changes nothing: no install, no
    download, nothing in the game folder. It writes only into the work folder: state.json and logs\<run>.log.

    Steps (each with a progress bar and an info line):
      1. Header: banner, version, log path.
      2. Tools: Python (3.9 or newer) and the packages of requirements.txt (import check with a script file, nothing
         installed), ffmpeg, Steamless (Steam only), RAD Video Tools (end credits). Search order: parameter path,
         PATH, known folders (Program Files, the per-user local program folder, WinGet packages), own bin folder.
         For every missing tool the source it would come from: winget id, then GitHub release, homepage last.
      3. Game: Steam (registry SteamPath, libraryfolders.vdf, appmanifest_8140.acf, installdir) and GOG (registry
         GOG.com\Games, gameName "Tomb Raider: Underworld", values path / exe). The folder must be confirmed
         (-GameDir skips that). tru.exe and its known backups are sorted by md5 (Steam original / Steamless
         output / GOG / patched by a build of this port / unknown). ModLoader is checked in the game folder.
      4. DLC files: pack10.000, pack11.000, credits_DLC1.wmv, credits_DLC2.wmv anywhere below -DlcDir, checked by
         size and md5 (with progress and a read watchdog).
      5. Space: free space on the drive of the work folder (and the game drive) against an estimate.
      6. Summary: one row per item, ready / missing / warning; exit code 0 = ready, 1 = something is missing,
         2 = error.

    SHA-256 rule (prepared for the install steps, applied to found tools in 0.1):
      (a) a sum of this project for the tested version: a different file = warning "not the tested version",
          the run goes on;
      (b) the source's sum for exactly this file (GitHub asset digest / sums file of the release): a different
          file = warning, default answer No, the file is used only after an explicit yes. Never a hard stop.
      -VerifyFile / -VerifySha256 run case (b) on a file of your choice.

.PARAMETER GameDir
    Game folder (with tru.exe). Skips the search and the confirmation.
.PARAMETER GameSource
    Which found install to offer first: Any (default), Steam or GOG.
.PARAMETER DlcDir
    Folder with your Xbox 360 DLC files (searched with all subfolders). Asked for when missing (interactive only).
.PARAMETER WorkDir
    Work folder (state.json, logs). Default: the folder trudlcport-work next to this script.
.PARAMETER PythonPath
    python.exe to use (file or folder).
.PARAMETER FfmpegPath
    ffmpeg.exe to use (file or folder).
.PARAMETER SteamlessPath
    Steamless.CLI.exe to use (file or folder).
.PARAMETER RadVideoPath
    radvideo64.exe to use (file or folder).
.PARAMETER RequirementsPath
    requirements.txt to check. Default: the repository root (two folders up), then next to this script.
.PARAMETER RequiredSpaceGB
    Override the space estimate for the work folder (GB).
.PARAMETER VerifyFile
    A file to check against -VerifySha256 as a source sum (case b of the SHA-256 rule).
.PARAMETER VerifySha256
    The source SHA-256 for -VerifyFile.
.PARAMETER WatchdogSeconds
    A file read or a tool call without progress for this long is reported and stopped waiting for (default 30).
.PARAMETER Yes
    Tests / non-interactive runs only: confirms the found game folder. Never accepts a source SHA-256 mismatch.
.PARAMETER Trace
    PowerShell line trace (Set-PSDebug -Trace 1).

.EXAMPLE
    .\Invoke-TruConverter.ps1 -DlcDir '..\xbox-content'
.EXAMPLE
    .\Invoke-TruConverter.ps1 -GameSource GOG -DlcDir '..\xbox-content' -WorkDir '..\trudlcport-work' -Yes -Verbose
#>
[CmdletBinding()]
param(
    [string]$GameDir,
    [ValidateSet('Any', 'Steam', 'GOG')][string]$GameSource = 'Any',
    [string]$DlcDir,
    [string]$WorkDir,
    [string]$PythonPath,
    [string]$FfmpegPath,
    [string]$SteamlessPath,
    [string]$RadVideoPath,
    [string]$RequirementsPath,
    [ValidateRange(0, 10000)][double]$RequiredSpaceGB = 0,
    [string]$VerifyFile,
    [string]$VerifySha256,
    [ValidateRange(5, 3600)][int]$WatchdogSeconds = 30,
    [switch]$Yes,
    [switch]$Trace
)

$ErrorActionPreference = 'Stop'
if ($PSBoundParameters.ContainsKey('Debug')) { $DebugPreference = 'Continue' }

$ConverterVersion = '0.1'
$ScriptDir = $PSScriptRoot
$RepoRoot = Split-Path -Parent (Split-Path -Parent $ScriptDir)
$LocalPrograms = [Environment]::GetFolderPath('LocalApplicationData')
$Script:LogFile = $null
$Script:State = $null
$Script:StatePath = $null
$Script:Rows = New-Object System.Collections.Generic.List[object]
$Script:Interactive = [Environment]::UserInteractive -and ![Console]::IsInputRedirected
$StepNames = @('tools', 'game', 'dlc', 'space', 'summary')

# ---- reference values ----------------------------------------------------------------------------------------------
# tru.exe md5. Steam / Steamless / GOG: upstream docs/INSTALL.md table "What you need" and scripts/install_dlc.py
# (STEAM_EXE_MD5, GOG_EXE_MD5); builds of this port: docs/EXE_PATCHES.md "Reference executables".
$KnownExes = @{
    'b36da327a320eab8b5c8464b27685840' = @{ Kind = 'steam'; Text = 'Steam v1.1 original (SteamStub)' }
    '56d1ce2dffa62f16354063da2df44d5a' = @{ Kind = 'steamless'; Text = 'Steam v1.1, Steamless-unpacked' }
    '76b4da2fd9178299065bb83412f324ef' = @{ Kind = 'gog'; Text = 'GOG' }
    'f47814ff116a4a33842bdb846bf97982' = @{ Kind = 'patched'; Text = 'patched by this port (scripts/build_exe.sh)' }
    '5560abacbc6968cdc17871c3ec8ca21c' = @{ Kind = 'patched'; Text = 'patched by this port (B138)' }
    '2b7ee74c37394be208195efd0952cd5f' = @{ Kind = 'patched'; Text = 'patched by this port (B270)' }
    'eee91f786b7d198a51de2b2d7c7cddab' = @{ Kind = 'patched'; Text = 'patched by this port (B274 stage)' }
    '6f795ed40271b3d91a45e654486b3de8' = @{ Kind = 'patched'; Text = 'patched by this port (fork build)' }
    '2ce1444f1a2bded1b6a7ac5ced9b3e1e' = @{ Kind = 'patched'; Text = 'patched by this port (fork build on B138, first)' }
    'a077a515b3d674faab281e8651a0d065' = @{ Kind = 'patched'; Text = 'patched by this port (fork build on B138)' }
}
# names under which install_dlc.py and the Windows scripts look for the original exe (scripts/install_dlc.py)
$ExeFileNames = @('tru.exe', 'tru.exe.unpacked.exe', 'tru.exe.steam_original', 'tru.exe.steam_original.unpacked.exe', 'tru.exe.steamless_original')
# binkw32.dll md5: the game's own RAD Bink (scripts/install_dlc.py RAD_BINK_MD5) and the ASI loader that comes with
# ModLoader v1.2 (docs/INSTALL.md "a newer GOG build ships the Ultimate ASI Loader as binkw32.dll (5afebc08...)")
$BinkOriginalMd5 = '2f912c88c18c4aa65b2153339482f320'
$BinkLoaderMd5 = '5afebc0847d876623197a59fe267cb26'
# Xbox 360 DLC files: size and md5 from docs/data/playerpath_manifest.json (player_inputs.xbox_dlc, built by
# tools/playerpath_manifest.py from the project's own Xbox copies)
$DlcFiles = @(
    @{ Name = 'pack10.000'; What = 'DLC 1 Beneath the Ashes'; Size = 973111296; Md5 = '5568bcf26ff41c37eb676805bb55da93' },
    @{ Name = 'pack11.000'; What = 'DLC 2 Lara''s Shadow'; Size = 1189642240; Md5 = '2af94eb5ab87be1b05c9c863dc2c088d' },
    @{ Name = 'credits_DLC1.wmv'; What = 'DLC 1 end credits'; Size = 44101260; Md5 = '386ee1c176ce7f296873733fd45b91b9' },
    @{ Name = 'credits_DLC2.wmv'; What = 'DLC 2 end credits'; Size = 46498561; Md5 = '7842a2bcbd015f0f47265a337461628d' }
)
# SHA-256 of the tool files this project tested with (case a of the SHA-256 rule), measured 2026-12-12 on the copies
# the project uses: ffmpeg = Get-Tools.ps1 ffmpeg 9.0.2 essentials (gyan.dev); ModLoader = release v1.2 (zip
# SHA-256 a97c23fb... in Install-TruAll.ps1). Steamless and RAD Video Tools: no tested file sum yet.
$TestedSums = @{
    'ffmpeg.exe'    = @{ Version = '9.0.2 essentials (gyan.dev)'; Sha256 = '3256173f3f8bffd7df12227c68adf68025edb1832273a9530688a7bb1ed8edec' }
    'ModLoader.asi' = @{ Version = 'ModLoader v1.2'; Sha256 = '5b7a6bb3ed2453eebd327dce1b728e324ff4786e15c5726c94a8a813421d2dd1' }
    'binkw32.dll'   = @{ Version = 'ModLoader v1.2 ASI loader proxy'; Sha256 = 'baba99929487b005bb9b168acfd852550055f22e5f1059c9032765209bb185e5' }
}
# where a missing tool would come from, in this order (winget ids measured with winget search on 2026-12-12)
$ToolOrigins = @{
    Python    = @{ Winget = 'Python.Python.3.13'; GitHub = ''; Homepage = 'https://www.python.org/downloads/windows/' }
    Ffmpeg    = @{ Winget = 'Gyan.FFmpeg'; GitHub = 'https://github.com/GyanD/codexffmpeg/releases'; Homepage = 'https://www.gyan.dev/ffmpeg/builds/' }
    Steamless = @{ Winget = 'atom0s.Steamless'; GitHub = 'https://github.com/atom0s/Steamless/releases'; Homepage = '' }
    ModLoader = @{ Winget = ''; GitHub = 'https://github.com/TombRaiderModding/ModLoader/releases'; Homepage = '' }
    RadVideo  = @{ Winget = ''; GitHub = ''; Homepage = 'https://www.radgametools.com/bnkdown.htm' }
}
$TestedVersions = @{ Python = '3.13'; Ffmpeg = '9.0.2'; Steamless = '3.1.0.5'; ModLoader = 'v1.2'; RadVideo = '-' }
$MinPythonVersion = [version]'3.9'

# ---- log, state, rows ------------------------------------------------------------------------------------------------
function Write-TruLog {
    param([string]$Message, [ValidateSet('INFO', 'VERBOSE', 'DEBUG', 'WARN', 'ERROR')][string]$Level = 'INFO')
    $Line = '{0} [{1}] {2}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff'), $Level, $Message
    if ($Script:LogFile) { Add-Content -LiteralPath $Script:LogFile -Value $Line -Encoding UTF8 }
    switch ($Level) {
        'INFO' { Write-Host $Message }
        'VERBOSE' { Write-Verbose $Message }
        'DEBUG' { Write-Debug $Message }
        'WARN' { Write-Warning $Message }
        'ERROR' { Write-Host $Message -ForegroundColor Red }
    }
}

function Write-TruBanner {
    $Banner = @'
  _                 _ _                       _
 | |_ _ __ _   _  __| | | ___ _ __   ___  _ __| |_
 | __| '__| | | |/ _` | |/ __| '_ \ / _ \| '__| __|
 | |_| |  | |_| | (_| | | (__| |_) | (_) | |  | |_
  \__|_|   \__,_|\__,_|_|\___| .__/ \___/|_|   \__|
                             |_|
'@
    foreach ($BannerLine in ($Banner -split "`r?`n")) { Write-TruLog $BannerLine }
}

function Show-TruStep {
    param([int]$Number, [string]$Title)
    $Percent = [int](($Number - 1) * 100 / ($StepNames.Count + 1))
    Write-Progress -Id 1 -Activity ('trudlcport converter {0} (pre-check)' -f $ConverterVersion) -Status $Title -PercentComplete $Percent
    Write-TruLog ''
    Write-TruLog ('[{0}/{1}] {2}' -f $Number, ($StepNames.Count + 1), $Title)
}

function Add-TruRow {
    param([string]$Item, [ValidateSet('ready', 'missing', 'warning', 'info')][string]$State, [string]$Detail)
    $Script:Rows.Add([pscustomobject]@{ Item = $Item; State = $State; Detail = $Detail })
    $Level = if ($State -eq 'warning') { 'WARN' } else { 'INFO' }
    Write-TruLog ('  {0,-8} {1}: {2}' -f $State, $Item, $Detail) -Level $Level
}

function New-TruState {
    $Steps = [ordered]@{}
    foreach ($StepName in $StepNames) { $Steps[$StepName] = [ordered]@{ status = 'pending'; time = $null; result = '' } }
    $Script:State = [ordered]@{
        converter = 'trudlcport'
        version   = $ConverterVersion
        mode      = 'pre-check (read-only)'
        started   = (Get-Date).ToString('s')
        updated   = (Get-Date).ToString('s')
        log       = $Script:LogFile
        steps     = $Steps
    }
    Save-TruState
}

function Save-TruState {
    $Script:State.updated = (Get-Date).ToString('s')
    $Json = $Script:State | ConvertTo-Json -Depth 6
    [IO.File]::WriteAllText($Script:StatePath, $Json, (New-Object System.Text.UTF8Encoding($false)))
}

function Set-TruStepState {
    param([string]$Step, [ValidateSet('pending', 'done', 'failed')][string]$Status, [string]$Result)
    $Script:State.steps[$Step] = [ordered]@{ status = $Status; time = (Get-Date).ToString('s'); result = $Result }
    Save-TruState
    Write-TruLog ('state {0} = {1}: {2}' -f $Step, $Status, $Result) -Level VERBOSE
}

function Confirm-TruChoice {
    # Yes / No question. Non-interactive: the default answer; -Yes answers yes only where AllowAutoYes is set.
    param([string]$Question, [bool]$DefaultYes, [bool]$AllowAutoYes)
    if ($AllowAutoYes -and $Yes) {
        Write-TruLog ('{0} -> yes (-Yes)' -f $Question)
        return $true
    }
    if (!$Script:Interactive) {
        Write-TruLog ('{0} -> {1} (non-interactive, default answer)' -f $Question, $(if ($DefaultYes) { 'yes' } else { 'no' }))
        return $DefaultYes
    }
    $Hint = if ($DefaultYes) { '[Y/n]' } else { '[y/N]' }
    $Answer = Read-Host ('{0} {1}' -f $Question, $Hint)
    Write-TruLog ('{0} -> answer "{1}"' -f $Question, $Answer) -Level VERBOSE
    if (!$Answer) { return $DefaultYes }
    return ($Answer.Trim() -match '^(y|yes|j|ja)$')
}

# ---- files and processes --------------------------------------------------------------------------------------------
function Read-TruChunk {
    # one read with the watchdog: no data within WatchdogSeconds = stop waiting and report where it hangs
    param([System.IO.Stream]$Stream, [byte[]]$Buffer, [string]$Path)
    $ReadTask = $Stream.ReadAsync($Buffer, 0, $Buffer.Length)
    if (!$ReadTask.Wait($WatchdogSeconds * 1000)) {
        throw ('Watchdog: no data from {0} for {1} s (at byte {2}).' -f $Path, $WatchdogSeconds, $Stream.Position)
    }
    return $ReadTask.Result
}

function Show-TruHashProgress {
    param([string]$Activity, [long]$Done, [long]$Total, [datetime]$Started)
    $Seconds = [Math]::Max(0.1, ((Get-Date) - $Started).TotalSeconds)
    $Percent = if ($Total -gt 0) { [int]($Done * 100 / $Total) } else { 100 }
    $Status = '{0:N0} of {1:N0} MB, {2:N0} MB/s' -f ($Done / 1MB), ($Total / 1MB), ($Done / 1MB / $Seconds)
    Write-Progress -Id 2 -ParentId 1 -Activity $Activity -Status $Status -PercentComplete $Percent
}

function Get-TruFileHash {
    # MD5 / SHA-256 with a progress bar, a VERBOSE line every 15 s and the read watchdog
    param([string]$Path, [ValidateSet('MD5', 'SHA256')][string]$Algorithm = 'MD5')
    $Hasher = if ($Algorithm -eq 'MD5') { [System.Security.Cryptography.MD5]::Create() } else { [System.Security.Cryptography.SHA256]::Create() }
    $Stream = [System.IO.File]::Open($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::Read)
    $Activity = '{0} {1}' -f $Algorithm, (Split-Path -Leaf $Path)
    try {
        $Buffer = New-Object byte[] (4MB)
        $Total = $Stream.Length
        $Done = [long]0
        $Started = Get-Date
        $LastLine = $Started
        while ($true) {
            $Count = Read-TruChunk -Stream $Stream -Buffer $Buffer -Path $Path
            if ($Count -le 0) { break }
            [void]$Hasher.TransformBlock($Buffer, 0, $Count, $null, 0)
            $Done += $Count
            Show-TruHashProgress -Activity $Activity -Done $Done -Total $Total -Started $Started
            if (((Get-Date) - $LastLine).TotalSeconds -lt 15) { continue }
            $LastLine = Get-Date
            Write-TruLog ('  {0}: {1:N0} of {2:N0} MB' -f $Activity, ($Done / 1MB), ($Total / 1MB)) -Level VERBOSE
        }
        [void]$Hasher.TransformFinalBlock($Buffer, 0, 0)
        $Hash = ([BitConverter]::ToString($Hasher.Hash) -replace '-', '').ToLowerInvariant()
        Write-TruLog ('{0} {1} = {2} ({3:N1} s)' -f $Algorithm, $Path, $Hash, ((Get-Date) - $Started).TotalSeconds) -Level DEBUG
        return $Hash
    }
    finally {
        $Stream.Dispose()
        $Hasher.Dispose()
        Write-Progress -Id 2 -ParentId 1 -Activity $Activity -Completed
    }
}

function ConvertTo-TruArgumentLine {
    param([string[]]$ArgumentList)
    $Quoted = foreach ($Argument in $ArgumentList) {
        if ($Argument -match '[\s"]') { '"' + ($Argument -replace '"', '\"') + '"' } else { $Argument }
    }
    return ($Quoted -join ' ')
}

function Split-TruLines {
    param([string]$Text)
    return @(($Text -split "`r?`n") | Where-Object { $_ -ne '' })
}

function Invoke-TruProcess {
    # runs a tool without a window, every output line to the log (DEBUG); a tool still running after the timeout is
    # reported with its PID and NOT ended
    param([string]$FilePath, [string[]]$ArgumentList, [int]$TimeoutSeconds = $WatchdogSeconds)
    $StartInfo = New-Object System.Diagnostics.ProcessStartInfo
    $StartInfo.FileName = $FilePath
    $StartInfo.Arguments = ConvertTo-TruArgumentLine $ArgumentList
    $StartInfo.UseShellExecute = $false
    $StartInfo.CreateNoWindow = $true
    $StartInfo.RedirectStandardOutput = $true
    $StartInfo.RedirectStandardError = $true
    $StartInfo.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $StartInfo.StandardErrorEncoding = [System.Text.Encoding]::UTF8
    Write-TruLog ('run "{0}" {1}' -f $FilePath, $StartInfo.Arguments) -Level DEBUG
    try { $Process = [System.Diagnostics.Process]::Start($StartInfo) }
    catch { return [pscustomobject]@{ ExitCode = $null; Output = @(); Why = $_.Exception.Message } }
    $OutTask = $Process.StandardOutput.ReadToEndAsync()
    $ErrTask = $Process.StandardError.ReadToEndAsync()
    if (!$Process.WaitForExit($TimeoutSeconds * 1000)) {
        $Why = 'still running after {0} s (PID {1}, not ended)' -f $TimeoutSeconds, $Process.Id
        Write-TruLog ('Watchdog: "{0}" {1}' -f $FilePath, $Why) -Level WARN
        return [pscustomobject]@{ ExitCode = $null; Output = @(); Why = $Why }
    }
    $Process.WaitForExit()
    $Output = @(Split-TruLines $OutTask.Result)
    $ErrorLines = @(Split-TruLines $ErrTask.Result)
    foreach ($OutLine in $Output) { Write-TruLog ('  out: {0}' -f $OutLine) -Level DEBUG }
    foreach ($ErrLine in $ErrorLines) { Write-TruLog ('  err: {0}' -f $ErrLine) -Level DEBUG }
    $Why = if ($ErrorLines.Count) { $ErrorLines[-1] } else { '' }
    return [pscustomobject]@{ ExitCode = $Process.ExitCode; Output = $Output; Why = $Why }
}

# ---- SHA-256 rule ---------------------------------------------------------------------------------------------------
function Test-TruSha256 {
    <#
    Kind Tested: Expected is this project's sum of the tested version; a mismatch is a warning, Continue stays true.
    Kind Source: Expected is the source's sum for exactly this file; a mismatch is a warning with default answer No,
    Continue is true only after an explicit yes (-Yes does not count). Never throws for a mismatch.
    #>
    param([string]$Path, [string]$Expected, [ValidateSet('Tested', 'Source')][string]$Kind, [string]$What)
    $Actual = Get-TruFileHash -Path $Path -Algorithm SHA256
    $Result = [pscustomobject]@{ Verdict = 'match'; Actual = $Actual; Expected = $Expected.ToLowerInvariant(); Continue = $true; Message = '' }
    if ($Actual -eq $Result.Expected) {
        $Result.Message = 'SHA-256 {0} = {1}' -f (Format-TruShort $Actual), $(if ($Kind -eq 'Tested') { 'tested version' } else { 'source sum' })
        return $Result
    }
    if ($Kind -eq 'Tested') {
        $Result.Verdict = 'not-tested'
        $Result.Message = 'not the tested version ({0}): SHA-256 {1}, tested {2}' -f $What, (Format-TruShort $Actual), (Format-TruShort $Result.Expected)
        return $Result
    }
    Write-TruLog ('{0}: SHA-256 {1} differs from the source sum {2}. The file may be damaged or replaced.' -f $Path, $Actual, $Result.Expected) -Level WARN
    $Result.Continue = Confirm-TruChoice -Question ('Use {0} anyway?' -f (Split-Path -Leaf $Path)) -DefaultYes $false -AllowAutoYes $false
    $Result.Verdict = if ($Result.Continue) { 'source-mismatch-accepted' } else { 'source-mismatch-declined' }
    $Result.Message = 'SHA-256 {0} differs from the source sum {1}; {2}' -f (Format-TruShort $Actual), (Format-TruShort $Result.Expected), $(if ($Result.Continue) { 'used after an explicit yes' } else { 'not used (default No)' })
    return $Result
}

function Format-TruShort {
    param([string]$Hash)
    if (!$Hash) { return '-' }
    return $Hash.Substring(0, [Math]::Min(8, $Hash.Length)) + '...'
}

function Test-TruTestedSum {
    # case (a) for a found tool file; Verdict 'no-reference' when the project has no tested sum for that file name
    param([string]$Path)
    $Name = Split-Path -Leaf $Path
    if (!$TestedSums.ContainsKey($Name)) { return [pscustomobject]@{ Verdict = 'no-reference'; Message = 'no tested SHA-256 for this file yet' } }
    $Reference = $TestedSums[$Name]
    return (Test-TruSha256 -Path $Path -Expected $Reference.Sha256 -Kind Tested -What $Reference.Version)
}

# ---- tool search ----------------------------------------------------------------------------------------------------
function Format-TruOrigin {
    param([hashtable]$Origin)
    $Parts = New-Object System.Collections.Generic.List[string]
    if ($Origin.Winget) { $Parts.Add('winget ' + $Origin.Winget) }
    if ($Origin.GitHub) { $Parts.Add('GitHub ' + $Origin.GitHub) }
    if ($Origin.Homepage) { $Parts.Add('homepage ' + $Origin.Homepage + ' (last way)') }
    return ('would come from: ' + ($Parts -join ' -> '))
}

function Get-TruOwnBinDirs {
    return @((Join-Path $ScriptDir 'bin'), (Join-Path $WorkDir 'bin'))
}

function Find-TruOnPath {
    param([string]$ExeName)
    $Commands = @(Get-Command $ExeName -All -CommandType Application -ErrorAction SilentlyContinue)
    foreach ($Command in $Commands) {
        if ($Command.Source -like '*\WindowsApps\*') { continue }
        Write-TruLog ('PATH candidate: {0}' -f $Command.Source) -Level DEBUG
        return $Command.Source
    }
    return $null
}

function Find-TruByPattern {
    param([string]$Pattern)
    Write-TruLog ('known-folder pattern: {0}' -f $Pattern) -Level DEBUG
    $Items = @(Get-Item -Path $Pattern -ErrorAction SilentlyContinue | Where-Object { !$_.PSIsContainer } | Sort-Object FullName -Descending)
    if (!$Items.Count) { return $null }
    return $Items[0].FullName
}

function Find-TruInOwnBin {
    param([string]$ExeName)
    foreach ($BinDir in (Get-TruOwnBinDirs)) {
        if (!(Test-Path -LiteralPath $BinDir -PathType Container)) { continue }
        $Hit = @(Get-ChildItem -LiteralPath $BinDir -Recurse -Depth 4 -File -Filter $ExeName -ErrorAction SilentlyContinue)
        if ($Hit.Count) { return $Hit[0].FullName }
    }
    return $null
}

function Resolve-TruParamTool {
    # a parameter path: the file itself or the exe inside the given folder
    param([string]$ParamPath, [string[]]$ExeNames)
    if (Test-Path -LiteralPath $ParamPath -PathType Leaf) { return (Resolve-Path -LiteralPath $ParamPath).Path }
    foreach ($ExeName in $ExeNames) {
        $Candidate = Join-Path $ParamPath $ExeName
        if (Test-Path -LiteralPath $Candidate -PathType Leaf) { return (Resolve-Path -LiteralPath $Candidate).Path }
    }
    return $null
}

function Find-TruTool {
    # search order: parameter -> PATH -> environment variable -> known folders -> own bin; returns Path / FoundBy
    param([string]$ParamPath, [string[]]$ExeNames, [string]$EnvName, [string[]]$KnownPatterns)
    if ($ParamPath) {
        $Hit = Resolve-TruParamTool -ParamPath $ParamPath -ExeNames $ExeNames
        $Note = if ($Hit) { 'parameter' } else { 'parameter path not found: ' + $ParamPath }
        return [pscustomobject]@{ Path = $Hit; FoundBy = $Note }
    }
    foreach ($ExeName in $ExeNames) {
        $Hit = Find-TruOnPath $ExeName
        if ($Hit) { return [pscustomobject]@{ Path = $Hit; FoundBy = 'PATH' } }
    }
    $EnvValue = if ($EnvName) { [Environment]::GetEnvironmentVariable($EnvName) } else { '' }
    if ($EnvValue) {
        $Hit = Resolve-TruParamTool -ParamPath $EnvValue -ExeNames $ExeNames
        if ($Hit) { return [pscustomobject]@{ Path = $Hit; FoundBy = ('environment ' + $EnvName) } }
    }
    foreach ($Pattern in $KnownPatterns) {
        $Hit = Find-TruByPattern $Pattern
        if ($Hit) { return [pscustomobject]@{ Path = $Hit; FoundBy = 'known folder' } }
    }
    foreach ($ExeName in $ExeNames) {
        $Hit = Find-TruInOwnBin $ExeName
        if ($Hit) { return [pscustomobject]@{ Path = $Hit; FoundBy = 'own bin' } }
    }
    return [pscustomobject]@{ Path = $null; FoundBy = 'not found' }
}

function Get-TruProgramRoots {
    return @(${env:ProgramFiles}, ${env:ProgramFiles(x86)}, $LocalPrograms, (Join-Path $LocalPrograms 'Programs')) | Where-Object { $_ }
}

function Get-TruFileVersion {
    param([string]$Path)
    $Info = (Get-Item -LiteralPath $Path).VersionInfo
    if ($Info.ProductVersion) { return $Info.ProductVersion.Trim() }
    if ($Info.FileVersion) { return $Info.FileVersion.Trim() }
    return 'no version info'
}

function Add-TruToolRow {
    # one summary row for a found / missing tool, with the tested-sum check (case a)
    param([string]$Item, [string]$Key, [pscustomobject]$Hit, [string]$Version)
    if (!$Hit.Path) {
        Add-TruRow $Item 'missing' ('{0}; {1}' -f $Hit.FoundBy, (Format-TruOrigin $ToolOrigins[$Key]))
        return
    }
    $Check = Test-TruTestedSum -Path $Hit.Path
    $State = if ($Check.Verdict -eq 'not-tested') { 'warning' } else { 'ready' }
    Add-TruRow $Item $State ('{0} ({1}), version {2}, tested {3}; {4}' -f $Hit.Path, $Hit.FoundBy, $Version, $TestedVersions[$Key], $Check.Message)
}

# ---- Python ---------------------------------------------------------------------------------------------------------
function Get-TruPythonRegistry {
    # PEP 514 entries (python.org installer), nothing is run
    $Found = New-Object System.Collections.Generic.List[string]
    foreach ($Hive in 'HKCU:\Software\Python\PythonCore', 'HKLM:\Software\Python\PythonCore', 'HKLM:\Software\WOW6432Node\Python\PythonCore') {
        foreach ($Key in @(Get-ChildItem -LiteralPath $Hive -ErrorAction SilentlyContinue)) {
            $Install = Get-ItemProperty -LiteralPath (Join-Path $Key.PSPath 'InstallPath') -ErrorAction SilentlyContinue
            if (!$Install) { continue }
            $Exe = if ($Install.ExecutablePath) { $Install.ExecutablePath } elseif ($Install.'(default)') { Join-Path $Install.'(default)' 'python.exe' } else { '' }
            if (!$Exe -or !(Test-Path -LiteralPath $Exe -PathType Leaf)) { continue }
            Write-TruLog ('Python candidate (registry {0}): {1}' -f $Key.PSChildName, $Exe) -Level DEBUG
            $Found.Add($Exe)
        }
    }
    return $Found
}

function Get-TruPythonCandidates {
    # parameter -> own venv in the work folder -> PATH -> registry -> known folders -> own bin
    $List = New-Object System.Collections.Generic.List[object]
    if ($PythonPath) {
        $Hit = Resolve-TruParamTool -ParamPath $PythonPath -ExeNames @('python.exe')
        $List.Add([pscustomobject]@{ Path = $Hit; FoundBy = $(if ($Hit) { 'parameter' } else { 'parameter path not found: ' + $PythonPath }) })
        return $List
    }
    $Venv = Join-Path $WorkDir 'venv\Scripts\python.exe'
    if (Test-Path -LiteralPath $Venv -PathType Leaf) { $List.Add([pscustomobject]@{ Path = $Venv; FoundBy = 'work folder venv' }) }
    $OnPath = Find-TruOnPath 'python.exe'
    if ($OnPath) { $List.Add([pscustomobject]@{ Path = $OnPath; FoundBy = 'PATH' }) }
    foreach ($Exe in (Get-TruPythonRegistry)) { $List.Add([pscustomobject]@{ Path = $Exe; FoundBy = 'registry (PEP 514)' }) }
    foreach ($Root in (Get-TruProgramRoots)) {
        $Hit = Find-TruByPattern (Join-Path $Root 'Python\Python3*\python.exe')
        if ($Hit) { $List.Add([pscustomobject]@{ Path = $Hit; FoundBy = 'known folder' }) }
        $Hit = Find-TruByPattern (Join-Path $Root 'Python3*\python.exe')
        if ($Hit) { $List.Add([pscustomobject]@{ Path = $Hit; FoundBy = 'known folder' }) }
    }
    $Own = Find-TruInOwnBin 'python.exe'
    if ($Own) { $List.Add([pscustomobject]@{ Path = $Own; FoundBy = 'own bin' }) }
    return $List
}

function Resolve-TruRequirements {
    if ($RequirementsPath) { return $RequirementsPath }
    foreach ($Candidate in @((Join-Path $RepoRoot 'requirements.txt'), (Join-Path $ScriptDir 'requirements.txt'))) {
        if (Test-Path -LiteralPath $Candidate -PathType Leaf) { return $Candidate }
    }
    return $null
}

function Invoke-TruPythonCheck {
    # runs tru_converter_imports.py (a script file, never -c) with one interpreter; returns the parsed JSON or $null
    param([string]$Python, [string]$Requirements)
    $CheckScript = Join-Path $ScriptDir 'tru_converter_imports.py'
    if (!(Test-Path -LiteralPath $CheckScript -PathType Leaf)) { throw ('Missing part of the converter: {0}' -f $CheckScript) }
    $ReqArgument = if ($Requirements) { $Requirements } else { '' }
    $Run = Invoke-TruProcess -FilePath $Python -ArgumentList @('-E', '-X', 'utf8', $CheckScript, $ReqArgument) -TimeoutSeconds ($WatchdogSeconds * 2)
    if ($Run.ExitCode -ne 0 -or !$Run.Output.Count) {
        Write-TruLog ('{0}: import check failed (exit {1}): {2}' -f $Python, $Run.ExitCode, $Run.Why) -Level VERBOSE
        return $null
    }
    try { return ($Run.Output[-1] | ConvertFrom-Json) }
    catch { Write-TruLog ('{0}: unreadable check output: {1}' -f $Python, $Run.Output[-1]) -Level VERBOSE }
    return $null
}

function Get-TruPythonScore {
    # ranking of a checked interpreter: new enough, then 64-bit, then all packages import, then search order
    param([pscustomobject]$Report)
    $Score = 0
    if ([version]$Report.python -ge $MinPythonVersion) { $Score += 4 }
    if ($Report.bits -eq 64) { $Score += 2 }
    if (!@($Report.packages | Where-Object { !$_.ok }).Count) { $Score += 1 }
    return $Score
}

function Select-TruPython {
    # every candidate is checked once; the best score wins, ties keep the search order
    param([object[]]$Candidates, [string]$Requirements)
    $Best = $null
    $Seen = @{}
    foreach ($Candidate in $Candidates) {
        if (!$Candidate.Path -or $Seen.ContainsKey($Candidate.Path.ToLowerInvariant())) { continue }
        $Seen[$Candidate.Path.ToLowerInvariant()] = $true
        $Report = Invoke-TruPythonCheck -Python $Candidate.Path -Requirements $Requirements
        if (!$Report) { continue }
        $Score = Get-TruPythonScore -Report $Report
        Write-TruLog ('Python {0} ({1}-bit) at {2}: score {3} of 7' -f $Report.python, $Report.bits, $Candidate.Path, $Score) -Level VERBOSE
        if ($Best -and $Best.Score -ge $Score) { continue }
        $Best = [pscustomobject]@{ Path = $Candidate.Path; FoundBy = $Candidate.FoundBy; Report = $Report; Score = $Score }
    }
    return $Best
}

function Add-TruPackageRow {
    param([pscustomobject]$Pick, [string]$Requirements)
    if (!$Requirements) {
        Add-TruRow 'Python packages' 'warning' 'requirements.txt not found (repository root or next to the script); not checked'
        return
    }
    if ($Pick.Report.error) {
        Add-TruRow 'Python packages' 'warning' ('{0}: {1}' -f $Requirements, $Pick.Report.error)
        return
    }
    $Packages = @($Pick.Report.packages)
    $Missing = @($Packages | Where-Object { !$_.ok })
    $Present = @($Packages | Where-Object { $_.ok } | ForEach-Object { '{0} {1}' -f $_.name, $_.version })
    foreach ($Package in $Missing) { Write-TruLog ('  {0} (import {1}): {2}' -f $Package.name, $Package.module, $Package.error) -Level VERBOSE }
    if (!$Missing.Count) {
        Add-TruRow 'Python packages' 'ready' ('{0} of {0} import ({1}): {2}' -f $Packages.Count, $Requirements, ($Present -join ', '))
        return
    }
    $MissingNames = @($Missing | ForEach-Object { $_.name }) -join ', '
    Add-TruRow 'Python packages' 'missing' ('{0} of {1} do not import: {2} ({3}); would be installed with pip into a venv in the work folder ({4})' -f $Missing.Count, $Packages.Count, $MissingNames, $Requirements, (Join-Path $WorkDir 'venv'))
}

function Test-TruPython {
    $Requirements = Resolve-TruRequirements
    Write-TruLog ('requirements file: {0}' -f $(if ($Requirements) { $Requirements } else { 'not found' })) -Level VERBOSE
    $Candidates = @(Get-TruPythonCandidates)
    Write-TruLog ('Python candidates: {0}' -f $Candidates.Count) -Level VERBOSE
    $Pick = Select-TruPython -Candidates $Candidates -Requirements $Requirements
    if (!$Pick) {
        $Why = if ($PythonPath) { 'not usable: ' + $PythonPath } else { 'no Python found' }
        Add-TruRow 'Python' 'missing' ('{0}; {1}' -f $Why, (Format-TruOrigin $ToolOrigins.Python))
        Add-TruRow 'Python packages' 'missing' 'not checked (no Python)'
        return 'Python missing'
    }
    $Version = [version]$Pick.Report.python
    if ($Version -lt $MinPythonVersion) {
        Add-TruRow 'Python' 'missing' ('{0} is Python {1}, need {2} or newer; {3}' -f $Pick.Path, $Version, $MinPythonVersion, (Format-TruOrigin $ToolOrigins.Python))
        Add-TruRow 'Python packages' 'missing' 'not checked (Python too old)'
        return ('Python {0} too old' -f $Version)
    }
    Add-TruRow 'Python' 'ready' ('{0} ({1}), Python {2} {3}-bit, need {4}+, tested {5}' -f $Pick.Path, $Pick.FoundBy, $Version, $Pick.Report.bits, $MinPythonVersion, $TestedVersions.Python)
    Add-TruPackageRow -Pick $Pick -Requirements $Requirements
    return ('Python {0}' -f $Version)
}

# ---- ffmpeg, Steamless, RAD Video Tools -----------------------------------------------------------------------------
function Find-TruFfmpeg {
    $WingetPackages = Join-Path $LocalPrograms 'Microsoft\WinGet\Packages'
    $Patterns = @(
        (Join-Path $WingetPackages 'Gyan.FFmpeg*\ffmpeg-*\bin\ffmpeg.exe'),
        (Join-Path $LocalPrograms 'Microsoft\WinGet\Links\ffmpeg.exe')
    )
    foreach ($Root in (Get-TruProgramRoots)) { $Patterns += (Join-Path $Root 'ffmpeg*\bin\ffmpeg.exe') }
    return (Find-TruTool -ParamPath $FfmpegPath -ExeNames @('ffmpeg.exe') -EnvName 'TRUDLC_FFMPEG' -KnownPatterns $Patterns)
}

function Get-TruFfmpegVersion {
    param([string]$Path)
    $Run = Invoke-TruProcess -FilePath $Path -ArgumentList @('-hide_banner', '-version')
    if ($Run.ExitCode -ne 0 -or !$Run.Output.Count) { return ('unknown ({0})' -f $Run.Why) }
    if ($Run.Output[0] -match '^ffmpeg version (\S+)') { return $Matches[1] }
    return $Run.Output[0]
}

function Find-TruSteamless {
    $WingetPackages = Join-Path $LocalPrograms 'Microsoft\WinGet\Packages'
    $Patterns = @(
        (Join-Path $WingetPackages 'atom0s.Steamless*\Steamless.CLI.exe'),
        (Join-Path $WingetPackages 'atom0s.Steamless*\*\Steamless.CLI.exe'),
        (Join-Path $LocalPrograms 'Microsoft\WinGet\Links\Steamless.CLI.exe')
    )
    foreach ($Root in (Get-TruProgramRoots)) {
        $Patterns += (Join-Path $Root 'Steamless*\Steamless.CLI.exe')
        $Patterns += (Join-Path $Root 'Steamless*\*\Steamless.CLI.exe')
    }
    return (Find-TruTool -ParamPath $SteamlessPath -ExeNames @('Steamless.CLI.exe') -KnownPatterns $Patterns)
}

function Find-TruRadVideo {
    # the folders credits_convert.py and Install-TruAll.ps1 search
    $Patterns = New-Object System.Collections.Generic.List[string]
    foreach ($Root in (Get-TruProgramRoots)) {
        foreach ($Sub in 'RADVideo', 'RAD Video Tools', 'RAD Game Tools\RAD Video Tools', 'RAD Game Tools', 'Epic Games Tools\RAD Video Tools', 'Bink') {
            $Patterns.Add((Join-Path (Join-Path $Root $Sub) 'radvideo64.exe'))
        }
    }
    return (Find-TruTool -ParamPath $RadVideoPath -ExeNames @('radvideo64.exe') -EnvName 'RAD_VIDEO_TOOLS' -KnownPatterns $Patterns)
}

function Test-TruTools {
    $PythonResult = Test-TruPython
    $Ffmpeg = Find-TruFfmpeg
    $FfmpegVersion = if ($Ffmpeg.Path) { Get-TruFfmpegVersion $Ffmpeg.Path } else { '' }
    Add-TruToolRow -Item 'ffmpeg' -Key 'Ffmpeg' -Hit $Ffmpeg -Version $FfmpegVersion
    $Script:Steamless = Find-TruSteamless
    Write-TruLog ('Steamless: {0} ({1}); needed or not is decided with the game exe' -f $Script:Steamless.Path, $Script:Steamless.FoundBy) -Level VERBOSE
    $Rad = Find-TruRadVideo
    $RadVersion = if ($Rad.Path) { Get-TruFileVersion $Rad.Path } else { '' }
    Add-TruToolRow -Item 'RAD Video Tools (end credits)' -Key 'RadVideo' -Hit $Rad -Version $RadVersion
    return ('{0}; ffmpeg {1}; Steamless {2}; RAD {3}' -f $PythonResult, $(if ($Ffmpeg.Path) { 'found' } else { 'missing' }), $(if ($Script:Steamless.Path) { 'found' } else { 'missing' }), $(if ($Rad.Path) { 'found' } else { 'missing' }))
}

# ---- game -----------------------------------------------------------------------------------------------------------
function Get-TruSteamLibraries {
    $SteamRoot = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    if (!$SteamRoot) { return @() }
    $SteamRoot = [IO.Path]::GetFullPath(($SteamRoot -replace '/', '\'))
    Write-TruLog ('Steam: SteamPath {0}' -f $SteamRoot) -Level DEBUG
    $Libraries = New-Object System.Collections.Generic.List[string]
    $Libraries.Add($SteamRoot)
    $Vdf = Join-Path $SteamRoot 'steamapps\libraryfolders.vdf'
    if (!(Test-Path -LiteralPath $Vdf -PathType Leaf)) { return $Libraries }
    foreach ($Match in [regex]::Matches([IO.File]::ReadAllText($Vdf), '"path"\s+"([^"]+)"')) {
        $Libraries.Add(($Match.Groups[1].Value -replace '\\\\', '\'))
    }
    return @($Libraries | Select-Object -Unique)
}

function Find-TruSteamGame {
    $Found = New-Object System.Collections.Generic.List[object]
    foreach ($Library in (Get-TruSteamLibraries)) {
        $Manifest = Join-Path $Library 'steamapps\appmanifest_8140.acf'
        Write-TruLog ('Steam library {0}: appmanifest_8140.acf {1}' -f $Library, (Test-Path -LiteralPath $Manifest)) -Level DEBUG
        if (!(Test-Path -LiteralPath $Manifest -PathType Leaf)) { continue }
        $Match = [regex]::Match([IO.File]::ReadAllText($Manifest), '"installdir"\s+"([^"]+)"')
        if (!$Match.Success) { continue }
        $Folder = Join-Path $Library ('steamapps\common\' + $Match.Groups[1].Value)
        $Found.Add([pscustomobject]@{ Source = 'Steam'; Path = $Folder; Exe = 'tru.exe'; Detail = ('Steam library, appmanifest_8140.acf installdir "{0}"' -f $Match.Groups[1].Value) })
    }
    return $Found
}

function Find-TruGogGame {
    $Found = New-Object System.Collections.Generic.List[object]
    foreach ($Hive in 'HKLM:\SOFTWARE\WOW6432Node\GOG.com\Games', 'HKLM:\SOFTWARE\GOG.com\Games') {
        foreach ($Key in @(Get-ChildItem -LiteralPath $Hive -ErrorAction SilentlyContinue)) {
            $Values = Get-ItemProperty -LiteralPath $Key.PSPath -ErrorAction SilentlyContinue
            if (!$Values -or $Values.gameName -ne 'Tomb Raider: Underworld' -or !$Values.path) { continue }
            $ExeName = if ($Values.exe) { Split-Path -Leaf $Values.exe } else { 'tru.exe' }
            $Found.Add([pscustomobject]@{ Source = 'GOG'; Path = $Values.path.TrimEnd('\'); Exe = $ExeName; Detail = ('GOG registry entry {0}' -f $Key.PSChildName) })
        }
        if ($Found.Count) { break }
    }
    return $Found
}

function Get-TruGameCandidates {
    $All = @(Find-TruSteamGame) + @(Find-TruGogGame)
    $All = @($All | Where-Object { $_ -and (Test-Path -LiteralPath (Join-Path $_.Path $_.Exe) -PathType Leaf) })
    if ($GameSource -eq 'Any') { return $All }
    $Preferred = @($All | Where-Object { $_.Source -eq $GameSource })
    $Others = @($All | Where-Object { $_.Source -ne $GameSource })
    return @($Preferred + $Others)
}

function Select-TruGame {
    # -GameDir wins; else the found installs, the first offered for confirmation (interactive: a number or Enter)
    if ($GameDir) {
        if (!(Test-Path -LiteralPath (Join-Path $GameDir 'tru.exe') -PathType Leaf)) { return [pscustomobject]@{ Path = $null; Why = ('no tru.exe in -GameDir {0}' -f $GameDir) } }
        return [pscustomobject]@{ Path = (Resolve-Path -LiteralPath $GameDir).Path; Source = 'parameter'; Detail = '-GameDir (not confirmed again)'; Why = '' }
    }
    $Candidates = @(Get-TruGameCandidates)
    if (!$Candidates.Count) { return [pscustomobject]@{ Path = $null; Why = 'no Steam or GOG install found; give the folder with -GameDir' } }
    for ($Index = 0; $Index -lt $Candidates.Count; $Index++) {
        Write-TruLog ('  [{0}] {1}: {2} ({3})' -f ($Index + 1), $Candidates[$Index].Source, $Candidates[$Index].Path, $Candidates[$Index].Detail)
    }
    $Choice = Read-TruGameChoice -Count $Candidates.Count
    if ($Choice -lt 0) { return [pscustomobject]@{ Path = $null; Why = 'found, but not confirmed (non-interactive without -Yes, or answered no); use -GameDir' } }
    $Pick = $Candidates[$Choice]
    return [pscustomobject]@{ Path = $Pick.Path; Source = $Pick.Source; Detail = ($Pick.Detail + ', confirmed'); Why = '' }
}

function Read-TruGameChoice {
    # index of the confirmed install, -1 = none
    param([int]$Count)
    if ($Count -eq 1 -or $Yes -or !$Script:Interactive) {
        $Ok = Confirm-TruChoice -Question 'Use game folder [1]?' -DefaultYes $false -AllowAutoYes $true
        if ($Ok) { return 0 }
        return -1
    }
    $Answer = Read-Host ('Which game folder? 1-{0}, Enter = 1, n = none' -f $Count)
    Write-TruLog ('game folder choice -> "{0}"' -f $Answer) -Level VERBOSE
    if (!$Answer) { return 0 }
    $Number = 0
    if (![int]::TryParse($Answer, [ref]$Number) -or $Number -lt 1 -or $Number -gt $Count) { return -1 }
    return ($Number - 1)
}

function Get-TruExeInventory {
    # md5 of tru.exe and the known backup names in the game folder (read only)
    param([string]$Folder)
    $Inventory = New-Object System.Collections.Generic.List[object]
    foreach ($Name in $ExeFileNames) {
        $Path = Join-Path $Folder $Name
        if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { continue }
        $Md5 = Get-TruFileHash -Path $Path -Algorithm MD5
        $Known = $KnownExes[$Md5]
        $Kind = if ($Known) { $Known.Kind } else { 'unknown' }
        $Text = if ($Known) { $Known.Text } else { 'unknown exe' }
        $Inventory.Add([pscustomobject]@{ Name = $Name; Md5 = $Md5; Kind = $Kind; Text = $Text })
        Write-TruLog ('  {0}: md5 {1} = {2}' -f $Name, $Md5, $Text) -Level VERBOSE
    }
    return $Inventory
}

function Add-TruExeRows {
    # game row (tru.exe class) and the row that says whether Steamless is needed
    param([pscustomobject]$Game, [object[]]$Inventory)
    $Main = @($Inventory | Where-Object { $_.Name -eq 'tru.exe' })[0]
    $Others = @($Inventory | Where-Object { $_.Name -ne 'tru.exe' } | ForEach-Object { '{0} = {1}' -f $_.Name, $_.Text })
    $OtherText = if ($Others.Count) { '; also ' + ($Others -join ', ') } else { '' }
    $State = if ($Main.Kind -eq 'unknown') { 'warning' } else { 'ready' }
    Add-TruRow 'Game' $State ('{0}: {1} ({2}); tru.exe md5 {3} = {4}{5}' -f $Game.Source, $Game.Path, $Game.Detail, $Main.Md5, $Main.Text, $OtherText)
    Add-TruSteamlessRow -Inventory $Inventory
}

function Add-TruSteamlessRow {
    param([object[]]$Inventory)
    $Base = @($Inventory | Where-Object { $_.Kind -eq 'steamless' -or $_.Kind -eq 'gog' })
    if ($Base.Count) {
        Add-TruRow 'Steamless' 'ready' ('not needed: {0} is already {1}' -f $Base[0].Name, $Base[0].Text)
        return
    }
    $Steam = @($Inventory | Where-Object { $_.Kind -eq 'steam' })
    if (!$Steam.Count) {
        Add-TruRow 'Game exe source' 'missing' 'no Steam original, Steamless output or GOG exe in the game folder (checked by md5); the exe patch needs one of them'
        return
    }
    $Hit = $Script:Steamless
    $Version = if ($Hit.Path) { Get-TruFileVersion $Hit.Path } else { '' }
    Write-TruLog ('Steamless needed: {0} is the Steam original' -f $Steam[0].Name) -Level VERBOSE
    Add-TruToolRow -Item ('Steamless (for {0})' -f $Steam[0].Name) -Key 'Steamless' -Hit $Hit -Version $Version
}

function Add-TruModLoaderRow {
    param([string]$Folder)
    $Asi = Join-Path $Folder 'ModLoader.asi'
    $Bink = Join-Path $Folder 'binkw32.dll'
    if (!(Test-Path -LiteralPath $Asi -PathType Leaf)) {
        Add-TruRow 'ModLoader' 'missing' ('no ModLoader.asi in the game folder; {0}' -f (Format-TruOrigin $ToolOrigins.ModLoader))
        return
    }
    $AsiCheck = Test-TruTestedSum -Path $Asi
    $BinkMd5 = if (Test-Path -LiteralPath $Bink -PathType Leaf) { Get-TruFileHash -Path $Bink -Algorithm MD5 } else { '' }
    $BinkText = Get-TruBinkText -Md5 $BinkMd5
    $State = if ($AsiCheck.Verdict -eq 'not-tested' -or $BinkMd5 -ne $BinkLoaderMd5) { 'warning' } else { 'ready' }
    Add-TruRow 'ModLoader' $State ('ModLoader.asi {0}, tested {1}; {2}' -f $AsiCheck.Message, $TestedVersions.ModLoader, $BinkText)
}

function Get-TruBinkText {
    param([string]$Md5)
    if (!$Md5) { return 'binkw32.dll missing (the ASI loader proxy that comes with ModLoader)' }
    if ($Md5 -eq $BinkLoaderMd5) { return 'binkw32.dll = ASI loader proxy (md5 5afebc08...)' }
    if ($Md5 -eq $BinkOriginalMd5) { return 'binkw32.dll is the game''s own RAD Bink: the ModLoader proxy is missing, ModLoader.asi is not loaded' }
    return ('binkw32.dll md5 {0}: not known' -f $Md5)
}

function Test-TruGame {
    $Game = Select-TruGame
    if (!$Game.Path) {
        Add-TruRow 'Game' 'missing' $Game.Why
        return $null
    }
    Write-TruLog ('game folder: {0} ({1})' -f $Game.Path, $Game.Source) -Level VERBOSE
    $Inventory = @(Get-TruExeInventory -Folder $Game.Path)
    Add-TruExeRows -Game $Game -Inventory $Inventory
    Add-TruModLoaderRow -Folder $Game.Path
    return $Game
}

# ---- DLC files ------------------------------------------------------------------------------------------------------
function Resolve-TruDlcDir {
    if ($DlcDir) { return $DlcDir }
    if (!$Script:Interactive) { return $null }
    $Answer = Read-Host 'Folder with your Xbox 360 DLC files (pack10.000, pack11.000, credits_DLC*.wmv; subfolders are searched)'
    Write-TruLog ('DLC folder answer: "{0}"' -f $Answer) -Level VERBOSE
    if (!$Answer) { return $null }
    return $Answer.Trim('"', ' ')
}

function Find-TruDlcCandidates {
    # every file below Root whose name is one of the wanted names (case-insensitive), grouped by name
    param([string]$Root)
    $Wanted = @{}
    foreach ($Spec in $DlcFiles) { $Wanted[$Spec.Name.ToLowerInvariant()] = New-Object System.Collections.Generic.List[object] }
    $Files = @(Get-ChildItem -LiteralPath $Root -Recurse -File -ErrorAction SilentlyContinue)
    Write-TruLog ('DLC folder {0}: {1} files below it' -f $Root, $Files.Count) -Level VERBOSE
    foreach ($File in $Files) {
        $Key = $File.Name.ToLowerInvariant()
        if (!$Wanted.ContainsKey($Key)) { continue }
        $Wanted[$Key].Add($File)
    }
    return $Wanted
}

function Test-TruDlcFile {
    # size first, then md5 of each same-size candidate; the first match wins
    param([hashtable]$Spec, [object[]]$Candidates)
    if (!$Candidates.Count) {
        Add-TruRow $Spec.Name 'missing' ('{0}: not found below the DLC folder' -f $Spec.What)
        return $false
    }
    $Notes = New-Object System.Collections.Generic.List[string]
    foreach ($File in $Candidates) {
        if ($File.Length -ne $Spec.Size) {
            $Notes.Add(('{0}: size {1:N0}, expected {2:N0}' -f $File.FullName, $File.Length, $Spec.Size))
            continue
        }
        Write-TruLog ('  md5 {0} ({1:N0} MB) ...' -f $File.FullName, ($File.Length / 1MB))
        $Md5 = Get-TruFileHash -Path $File.FullName -Algorithm MD5
        if ($Md5 -eq $Spec.Md5) {
            Add-TruRow $Spec.Name 'ready' ('{0}: {1}, md5 ok ({2})' -f $Spec.What, $File.FullName, (Format-TruShort $Md5))
            return $true
        }
        $Notes.Add(('{0}: md5 {1}, expected {2}' -f $File.FullName, $Md5, $Spec.Md5))
    }
    Add-TruRow $Spec.Name 'warning' ('{0}: found, but not the known file (other version or damaged): {1}' -f $Spec.What, ($Notes -join '; '))
    return $false
}

function Test-TruDlc {
    $Root = Resolve-TruDlcDir
    if (!$Root) {
        Add-TruRow 'DLC files' 'missing' 'no DLC folder given: start again with -DlcDir <folder with pack10.000, pack11.000, credits_DLC1.wmv, credits_DLC2.wmv> (subfolders are searched)'
        return 'no DLC folder'
    }
    if (!(Test-Path -LiteralPath $Root -PathType Container)) {
        Add-TruRow 'DLC files' 'missing' ('DLC folder not found: {0}' -f $Root)
        return 'DLC folder not found'
    }
    $Found = Find-TruDlcCandidates -Root $Root
    $Ready = 0
    $Seen = 0
    foreach ($Spec in $DlcFiles) {
        # ToArray(): @() around a generic List throws "argument types do not match" in Windows PowerShell 5.1 here
        $Candidates = $Found[$Spec.Name.ToLowerInvariant()].ToArray()
        $Seen += $Candidates.Count
        if (Test-TruDlcFile -Spec $Spec -Candidates $Candidates) { $Ready++ }
    }
    if (!$Seen) {
        Write-TruLog ('No DLC file below {0}. Point -DlcDir at the folder that holds pack10.000 / pack11.000.' -f $Root) -Level WARN
    }
    return ('{0} of {1} DLC files ok' -f $Ready, $DlcFiles.Count)
}

# ---- space ----------------------------------------------------------------------------------------------------------
function Get-TruSpaceEstimate {
    <#
    ESTIMATE, not measured for the converter yet. Parts:
      Xbox DLC files unpacked in the work folder: assumed as large as pack10.000 + pack11.000 (2.16 GB, sizes from
        docs/data/playerpath_manifest.json) - the real unpacked size is not measured;
      built PC files (mods): 2 GB (docs/INSTALL.md: "the new mods\ (2 GB)");
      end credits: 1.5 GB temporary (docs/INSTALL.md: "The credits need about 1.5 GB of temporary space");
      Python venv with the packages: 0.5 GB (assumption);
      plus 25 % margin.
    #>
    $PackBytes = [double]0
    foreach ($Spec in $DlcFiles) { if ($Spec.Name -like 'pack*') { $PackBytes += $Spec.Size } }
    $Sum = $PackBytes + 2GB + 1.5GB + 0.5GB
    return [Math]::Ceiling($Sum * 1.25 / 1GB)
}

function Get-TruFreeSpace {
    param([string]$Path)
    $Root = [IO.Path]::GetPathRoot([IO.Path]::GetFullPath($Path))
    $Drive = New-Object System.IO.DriveInfo($Root)
    return [pscustomobject]@{ Root = $Root; Free = [double]$Drive.AvailableFreeSpace; Total = [double]$Drive.TotalSize }
}

function Add-TruSpaceRow {
    param([string]$Item, [string]$Path, [double]$NeedGB, [string]$Why)
    try { $Space = Get-TruFreeSpace -Path $Path }
    catch {
        Add-TruRow $Item 'warning' ('free space not readable for {0}: {1}' -f $Path, $_.Exception.Message)
        return
    }
    $FreeGB = $Space.Free / 1GB
    $State = if ($FreeGB -ge $NeedGB) { 'ready' } else { 'missing' }
    Add-TruRow $Item $State ('{0} {1:N1} GB free of {2:N1} GB, need about {3:N1} GB ({4})' -f $Space.Root, $FreeGB, ($Space.Total / 1GB), $NeedGB, $Why)
}

function Test-TruSpace {
    param([pscustomobject]$Game)
    $Estimate = Get-TruSpaceEstimate
    $NeedGB = if ($RequiredSpaceGB -gt 0) { $RequiredSpaceGB } else { $Estimate }
    $Why = if ($RequiredSpaceGB -gt 0) { '-RequiredSpaceGB' } else { 'estimate, not measured: unpacked DLC + 2 GB mods + 1.5 GB credits + 0.5 GB venv + 25 %' }
    # the game drive gets the new mods folder (2 GB, docs/INSTALL.md) + margin; same drive = both needs together
    $GameNeedGB = 2.5
    $SameDrive = $Game -and $Game.Path -and ([IO.Path]::GetPathRoot($Game.Path) -eq [IO.Path]::GetPathRoot([IO.Path]::GetFullPath($WorkDir)))
    if ($SameDrive) {
        Add-TruSpaceRow -Item 'Space (work folder + game)' -Path $WorkDir -NeedGB ($NeedGB + $GameNeedGB) -Why ($Why + '; game folder on the same drive: + 2.5 GB')
        return ('need {0} GB + {1} GB on one drive' -f $NeedGB, $GameNeedGB)
    }
    Add-TruSpaceRow -Item 'Space (work folder)' -Path $WorkDir -NeedGB $NeedGB -Why $Why
    if ($Game -and $Game.Path) { Add-TruSpaceRow -Item 'Space (game drive)' -Path $Game.Path -NeedGB $GameNeedGB -Why 'new mods folder 2 GB (docs/INSTALL.md) + margin' }
    return ('need {0} GB work folder, {1} GB game drive' -f $NeedGB, $GameNeedGB)
}

# ---- source sum check on request (case b) ---------------------------------------------------------------------------
function Test-TruVerifyRequest {
    if (!$VerifyFile) { return }
    if (!$VerifySha256 -or $VerifySha256 -notmatch '^[0-9a-fA-F]{64}$') {
        Add-TruRow 'Source SHA-256 check' 'warning' '-VerifyFile needs -VerifySha256 with 64 hex digits'
        return
    }
    if (!(Test-Path -LiteralPath $VerifyFile -PathType Leaf)) {
        Add-TruRow 'Source SHA-256 check' 'warning' ('file not found: {0}' -f $VerifyFile)
        return
    }
    $Check = Test-TruSha256 -Path $VerifyFile -Expected $VerifySha256 -Kind Source -What 'source sum'
    $State = if ($Check.Verdict -eq 'match') { 'ready' } else { 'warning' }
    Add-TruRow 'Source SHA-256 check' $State ('{0}: {1}' -f $VerifyFile, $Check.Message)
}

# ---- summary --------------------------------------------------------------------------------------------------------
function Write-TruSummary {
    $Table = ($Script:Rows | Format-Table -AutoSize -Wrap -Property Item, State, Detail | Out-String -Width 220) -split "`r?`n"
    foreach ($TableLine in $Table) {
        if (!$TableLine.Trim()) { continue }
        Write-TruLog $TableLine
    }
    $Missing = @($Script:Rows | Where-Object { $_.State -eq 'missing' }).Count
    $Warnings = @($Script:Rows | Where-Object { $_.State -eq 'warning' }).Count
    $ReadyCount = @($Script:Rows | Where-Object { $_.State -eq 'ready' }).Count
    $Verdict = if ($Missing) { 'NOT READY: something is missing' } else { 'READY' }
    Write-TruLog ('{0} - ready {1}, missing {2}, warning {3}. Nothing was changed (version {4} only checks).' -f $Verdict, $ReadyCount, $Missing, $Warnings, $ConverterVersion)
    return [pscustomobject]@{ Missing = $Missing; Warnings = $Warnings; Ready = $ReadyCount }
}

function Resolve-TruWorkDir {
    if (!$WorkDir) { $Script:WorkDir = Join-Path $ScriptDir 'trudlcport-work' }
    $Script:WorkDir = [IO.Path]::GetFullPath($Script:WorkDir)
    New-Item -ItemType Directory -Force -Path (Join-Path $Script:WorkDir 'logs') | Out-Null
}

# ---- main -----------------------------------------------------------------------------------------------------------
$ExitCode = 2
# English number format in the output and the log, whatever the system language
[System.Threading.Thread]::CurrentThread.CurrentCulture = [System.Globalization.CultureInfo]::InvariantCulture
try {
    Resolve-TruWorkDir
    $WorkDir = $Script:WorkDir
    $Script:LogFile = Join-Path $WorkDir ('logs\Invoke-TruConverter_{0}.log' -f (Get-Date -Format 'yyyyMMdd_HHmmss'))
    $Script:StatePath = Join-Path $WorkDir 'state.json'
    if ($Trace) { Set-PSDebug -Trace 1 }
    Show-TruStep -Number 1 -Title 'Header'
    Write-TruBanner
    Write-TruLog ('trudlcport converter {0} - pre-check only, changes nothing' -f $ConverterVersion)
    Write-TruLog ('Log:         {0}' -f $Script:LogFile)
    Write-TruLog ('Work folder: {0} (state.json)' -f $WorkDir)
    Write-TruLog ('PowerShell {0}, interactive {1}, -Yes {2}' -f $PSVersionTable.PSVersion, $Script:Interactive, [bool]$Yes) -Level VERBOSE
    New-TruState

    Show-TruStep -Number 2 -Title 'Tools'
    Set-TruStepState -Step 'tools' -Status 'done' -Result (Test-TruTools)

    Show-TruStep -Number 3 -Title 'Game'
    $Game = Test-TruGame
    $GameResult = if ($Game) { '{0} {1}' -f $Game.Source, $Game.Path } else { 'not found / not confirmed' }
    Set-TruStepState -Step 'game' -Status $(if ($Game) { 'done' } else { 'failed' }) -Result $GameResult

    Show-TruStep -Number 4 -Title 'DLC files'
    $DlcResult = Test-TruDlc
    Set-TruStepState -Step 'dlc' -Status $(if ($DlcResult -like ('{0} of {0} *' -f $DlcFiles.Count)) { 'done' } else { 'failed' }) -Result $DlcResult

    Show-TruStep -Number 5 -Title 'Space'
    Set-TruStepState -Step 'space' -Status 'done' -Result (Test-TruSpace -Game $Game)
    Test-TruVerifyRequest

    Show-TruStep -Number 6 -Title 'Summary'
    $Summary = Write-TruSummary
    $ExitCode = if ($Summary.Missing) { 1 } else { 0 }
    Set-TruStepState -Step 'summary' -Status 'done' -Result ('exit {0}: ready {1}, missing {2}, warning {3}' -f $ExitCode, $Summary.Ready, $Summary.Missing, $Summary.Warnings)
}
catch {
    $ExitCode = 2
    Write-TruLog ('ERROR: {0}' -f $_.Exception.Message) -Level ERROR
    Write-TruLog $_.ScriptStackTrace -Level DEBUG
    if ($Script:State) { Set-TruStepState -Step 'summary' -Status 'failed' -Result ('exit 2: ' + $_.Exception.Message) }
}
finally {
    if ($Trace) { Set-PSDebug -Off }
    Write-Progress -Id 1 -Activity 'trudlcport converter' -Completed
    if ($Script:LogFile) { Write-Host ('Log: {0}' -f $Script:LogFile) }
    Write-Host ('Exit code: {0}' -f $ExitCode)
}
exit $ExitCode
