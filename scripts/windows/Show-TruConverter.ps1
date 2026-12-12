#Requires -Version 5.1
<#
.SYNOPSIS
    trudlcport converter, window face (WPF): the same checks and installs as Invoke-TruConverter.ps1, with fields, one
    row per tool, progress bar, log and summary. German / English with a flag switch.

.DESCRIPTION
    Working name, like the converter. One engine, two faces: the window loads Invoke-TruConverter.ps1 with -NoRun
    (functions and tables only) and calls the same functions; there is no second logic here. Every run (Check, Apply,
    the search for the game at start) runs in its own background runspace, so the window never blocks; the engine
    hands log lines, rows and progress through a queue that a timer of the window reads.

    Check changes nothing (like the terminal without -Apply). Apply installs missing tools after a confirmation, as
    chosen per tool row with the button "Install / Path" (install, use a path, skip, or ask during the run).
    Questions of the engine (e.g. a SHA-256 that differs from the source) appear as a dialog. The game folder is never
    written (0.3 converts nothing).

    Nothing is saved: no settings file, the language is not remembered. One log file per window run in
    <work folder>\logs\Show-TruConverter_<time>.log; the engine writes its own log next to it.

.PARAMETER GameDir
    Game folder (with tru.exe); counts as confirmed.
.PARAMETER DlcDir
    Folder with the Xbox 360 DLC files (subfolders are searched).
.PARAMETER WorkDir
    Work folder (state.json, logs, bin, venv). Default: the converter's default (trudlcport-work next to the scripts).
.PARAMETER Language
    de or en; default: the Windows display language.
.PARAMETER AutoCheck
    Start "Check" when the window opens.
.PARAMETER TestSnapshot
    Tests only: PNG path. After the first run the window saves an image of itself (only the window, rendered by WPF,
    nothing else on the screen) and closes. Engine questions get their default answer; the window closes itself
    after 300 s at the latest.
.PARAMETER TestMock
    Tests only: handed to the engine (see Invoke-TruConverter.ps1).
.PARAMETER Trace
    PowerShell line trace (Set-PSDebug -Trace 1) for the window and the engine.
.PARAMETER NoWindow
    Only define functions and texts, no window (for tests).

.EXAMPLE
    powershell.exe -NoProfile -STA -File .\Show-TruConverter.ps1
.EXAMPLE
    powershell.exe -NoProfile -STA -File .\Show-TruConverter.ps1 -DlcDir '..\xbox-content' -AutoCheck
#>
[CmdletBinding()]
param(
    [string]$GameDir,
    [string]$DlcDir,
    [string]$WorkDir,
    [ValidateSet('', 'de', 'en')][string]$Language = '',
    [switch]$AutoCheck,
    [string]$TestSnapshot,
    [string]$TestMock,
    [switch]$Trace,
    [switch]$NoWindow
)

$ErrorActionPreference = 'Stop'
if ($PSBoundParameters.ContainsKey('Debug')) { $DebugPreference = 'Continue' }
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase, System.Windows.Forms

if (!$NoWindow -and [System.Threading.Thread]::CurrentThread.GetApartmentState() -ne 'STA') {
    [void][System.Windows.MessageBox]::Show('Bitte mit -STA starten / Please start with -STA:' + "`n`n" +
        'powershell.exe -NoProfile -STA -File "<path>\Show-TruConverter.ps1"', 'trudlcport converter')
    return
}

$GuiDir = $PSScriptRoot
$EnginePath = Join-Path $GuiDir 'Invoke-TruConverter.ps1'
$Script:GuiLogFile = $null
$Script:Lang = 'en'
$Script:Controls = @{}
$Script:Job = $null
$Script:Sync = $null
$Script:Asking = $false
$Script:ToolChoices = @{}
$Script:ToolStates = @{}
$Script:SummaryRows = New-Object 'System.Collections.ObjectModel.ObservableCollection[object]'
$Script:StepPercent = 0
$Script:StepSpan = 0
$Script:LastExit = $null
$Script:SnapshotDone = $false
$ToolKeys = @('Python', 'Packages', 'Ffmpeg', 'Steamless', 'RadVideo', 'ModLoader')
$ToolExeNames = @{ Python = 'python.exe'; Packages = 'python.exe'; Ffmpeg = 'ffmpeg.exe'; Steamless = 'Steamless.CLI.exe'; RadVideo = 'radvideo64.exe'; ModLoader = 'ModLoader.asi' }

# ---- texts (DE / EN) ------------------------------------------------------------------------------------------------
$Texts = @{
    de = @{
        Title          = 'trudlcport Konverter'
        Subtitle       = 'Xbox-360-DLCs für Tomb Raider: Underworld auf dem PC - prüfen und Werkzeuge einrichten (Arbeitsname)'
        GameLabel      = 'Spielordner'
        GameConfirm    = 'bestätigt'
        DlcLabel       = 'DLC-Ordner'
        WorkLabel      = 'Arbeitsordner (optional)'
        Browse         = 'Auswählen...'
        ToolsHeader    = 'Werkzeuge'
        LogHeader      = 'Protokoll'
        SummaryHeader  = 'Zusammenfassung'
        ColItem        = 'Punkt'
        ColState       = 'Status'
        ColDetail      = 'Einzelheiten'
        Check          = 'Prüfen'
        Apply          = 'Anwenden'
        Close          = 'Schließen'
        ToolButton     = 'Install / Pfad'
        MenuInstall    = 'Installieren (bei Anwenden)'
        MenuPath       = 'Pfad angeben...'
        MenuSkip       = 'Überspringen'
        MenuAsk        = 'Beim Anwenden fragen'
        ChoiceAsk      = 'Anwenden: fragen'
        ChoiceInstall  = 'Anwenden: installieren'
        ChoiceSkip     = 'Anwenden: überspringen'
        ChoicePath     = 'Anwenden: Pfad'
        'State.ready'   = 'bereit'
        'State.missing' = 'fehlt'
        'State.warning' = 'Warnung'
        'State.info'    = 'Info'
        'State.none'    = 'nicht geprüft'
        'Tool.Python'    = 'Python'
        'Tool.Packages'  = 'Python-Pakete'
        'Tool.Ffmpeg'    = 'ffmpeg'
        'Tool.Steamless' = 'Steamless'
        'Tool.RadVideo'  = 'RAD Video Tools (Abspann)'
        'Tool.ModLoader' = 'ModLoader'
        Idle           = 'Bereit. "Prüfen" ändert nichts.'
        Searching      = 'Suche nach dem Spiel (Steam, GOG) ...'
        Running        = 'läuft'
        Finished       = 'fertig, Exitcode {0}'
        Failed         = 'Fehler: {0}'
        VerdictReady   = 'BEREIT - bereit {0}, fehlt {1}, Warnung {2}'
        VerdictMissing = 'NICHT BEREIT: etwas fehlt - bereit {0}, fehlt {1}, Warnung {2}'
        Stopped        = ' (vom Nutzer gestoppt)'
        GameFound      = 'gefunden: {0}'
        GameNone       = 'kein Steam- oder GOG-Spiel gefunden - Ordner auswählen'
        GameUnconfirmed = 'Spielordner nicht bestätigt: der Konverter fragt beim Lauf nach.'
        ApplyConfirm   = 'Anwenden installiert fehlende Werkzeuge so, wie je Zeile gewählt (winget, GitHub-Release, Python-Pakete in eine venv im Arbeitsordner). Der Spielordner wird nicht verändert. Weiter?'
        ChoiceQuestion = '{0} fehlt.' + "`n`n" + 'Ja = installieren, Nein = überspringen, Abbrechen = stoppen.' + "`n" + '(Einen Pfad wählst du vor dem Anwenden mit dem Knopf der Zeile.)'
        QuestionTitle  = 'Frage des Konverters'
        CloseBusy      = 'Ein Lauf ist noch aktiv. Trotzdem schließen? Laufende Installationen (winget, pip) werden nicht beendet.'
        EngineMissing  = 'Invoke-TruConverter.ps1 fehlt neben diesem Skript: {0}'
    }
    en = @{
        Title          = 'trudlcport converter'
        Subtitle       = 'Xbox 360 DLCs for Tomb Raider: Underworld on PC - check and set up the tools (working name)'
        GameLabel      = 'Game folder'
        GameConfirm    = 'confirmed'
        DlcLabel       = 'DLC folder'
        WorkLabel      = 'Work folder (optional)'
        Browse         = 'Choose...'
        ToolsHeader    = 'Tools'
        LogHeader      = 'Log'
        SummaryHeader  = 'Summary'
        ColItem        = 'Item'
        ColState       = 'State'
        ColDetail      = 'Detail'
        Check          = 'Check'
        Apply          = 'Apply'
        Close          = 'Close'
        ToolButton     = 'Install / Path'
        MenuInstall    = 'Install (on Apply)'
        MenuPath       = 'Use a path...'
        MenuSkip       = 'Skip'
        MenuAsk        = 'Ask during Apply'
        ChoiceAsk      = 'Apply: ask'
        ChoiceInstall  = 'Apply: install'
        ChoiceSkip     = 'Apply: skip'
        ChoicePath     = 'Apply: path'
        'State.ready'   = 'ready'
        'State.missing' = 'missing'
        'State.warning' = 'warning'
        'State.info'    = 'info'
        'State.none'    = 'not checked'
        'Tool.Python'    = 'Python'
        'Tool.Packages'  = 'Python packages'
        'Tool.Ffmpeg'    = 'ffmpeg'
        'Tool.Steamless' = 'Steamless'
        'Tool.RadVideo'  = 'RAD Video Tools (credits)'
        'Tool.ModLoader' = 'ModLoader'
        Idle           = 'Ready. "Check" changes nothing.'
        Searching      = 'Looking for the game (Steam, GOG) ...'
        Running        = 'running'
        Finished       = 'finished, exit code {0}'
        Failed         = 'Error: {0}'
        VerdictReady   = 'READY - ready {0}, missing {1}, warning {2}'
        VerdictMissing = 'NOT READY: something is missing - ready {0}, missing {1}, warning {2}'
        Stopped        = ' (stopped by the user)'
        GameFound      = 'found: {0}'
        GameNone       = 'no Steam or GOG install found - choose the folder'
        GameUnconfirmed = 'Game folder not confirmed: the converter asks during the run.'
        ApplyConfirm   = 'Apply installs missing tools as chosen per row (winget, GitHub release, Python packages into a venv in the work folder). The game folder is not changed. Go on?'
        ChoiceQuestion = '{0} is missing.' + "`n`n" + 'Yes = install, No = skip, Cancel = stop.' + "`n" + '(Choose a path before Apply with the button of the row.)'
        QuestionTitle  = 'Question of the converter'
        CloseBusy      = 'A run is still active. Close anyway? Running installs (winget, pip) are not ended.'
        EngineMissing  = 'Invoke-TruConverter.ps1 is missing next to this script: {0}'
    }
}

function Get-GuiText {
    param([string]$Key)
    $Table = $Texts[$Script:Lang]
    if ($Table.ContainsKey($Key)) { return $Table[$Key] }
    return $Key
}

# ---- log of the window ----------------------------------------------------------------------------------------------
function Write-GuiLog {
    param([string]$Message, [ValidateSet('INFO', 'VERBOSE', 'DEBUG', 'WARN', 'ERROR')][string]$Level = 'INFO')
    $Line = '{0} [{1}] {2}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff'), $Level, $Message
    if ($Script:GuiLogFile) { Add-Content -LiteralPath $Script:GuiLogFile -Value $Line -Encoding UTF8 }
    switch ($Level) {
        'VERBOSE' { Write-Verbose $Message }
        'DEBUG' { Write-Debug $Message }
        'WARN' { Write-Warning $Message }
        'ERROR' { Write-Host $Message -ForegroundColor Red }
    }
}

function Resolve-GuiWorkDir {
    # the folder of the window log: -WorkDir, else the converter's default
    if ($WorkDir) { return [IO.Path]::GetFullPath($WorkDir) }
    return (Join-Path $GuiDir 'trudlcport-work')
}

function Open-GuiLog {
    $LogDir = Join-Path (Resolve-GuiWorkDir) 'logs'
    New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
    $Script:GuiLogFile = Join-Path $LogDir ('Show-TruConverter_{0}.log' -f (Get-Date -Format 'yyyyMMdd_HHmmss'))
    Write-GuiLog ('window started: PowerShell {0}, {1}, engine {2}' -f $PSVersionTable.PSVersion, [System.Threading.Thread]::CurrentThread.GetApartmentState(), $EnginePath)
}

# ---- colours ------------------------------------------------------------------------------------------------------
function Get-GuiBrush {
    # console colour names of the engine -> readable colours on a light background
    param([string]$ColorName)
    $Hex = switch ($ColorName) {
        'DarkGreen' { '#1B5E20' }
        'Green' { '#2E7D32' }
        'Yellow' { '#9A6700' }
        'Red' { '#C62828' }
        default { '#555555' }
    }
    $Brush = New-Object System.Windows.Media.SolidColorBrush ([System.Windows.Media.ColorConverter]::ConvertFromString($Hex))
    $Brush.Freeze()
    return $Brush
}

function Get-GuiStateColor {
    param([string]$State)
    switch ($State) {
        'ready' { return 'Green' }
        'missing' { return 'Red' }
        'warning' { return 'Yellow' }
    }
    return 'Gray'
}

# ---- window (XAML) --------------------------------------------------------------------------------------------------
$XamlText = @'
<Window xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
        Title="trudlcport converter" Width="1100" Height="860" MinWidth="860" MinHeight="640"
        WindowStartupLocation="CenterScreen" FontFamily="Segoe UI" FontSize="13">
  <Window.Resources>
    <Style x:Key="Flag" TargetType="Button">
      <Setter Property="Padding" Value="5,4"/>
      <Setter Property="BorderThickness" Value="2"/>
      <Setter Property="Margin" Value="6,0,0,0"/>
      <Setter Property="Background" Value="White"/>
      <Setter Property="VerticalAlignment" Value="Top"/>
    </Style>
    <Style x:Key="Action" TargetType="Button">
      <Setter Property="Padding" Value="16,5"/>
      <Setter Property="Margin" Value="8,0,0,0"/>
      <Setter Property="MinWidth" Value="100"/>
    </Style>
    <Style x:Key="Small" TargetType="Button">
      <Setter Property="Padding" Value="10,2"/>
      <Setter Property="Margin" Value="6,2,0,2"/>
    </Style>
    <Style x:Key="Label" TargetType="TextBlock">
      <Setter Property="VerticalAlignment" Value="Center"/>
      <Setter Property="Margin" Value="0,0,10,0"/>
    </Style>
    <Style x:Key="Cell" TargetType="TextBlock">
      <Setter Property="VerticalAlignment" Value="Center"/>
      <Setter Property="Margin" Value="0,0,10,0"/>
      <Setter Property="TextTrimming" Value="CharacterEllipsis"/>
    </Style>
  </Window.Resources>
  <Border x:Name="RootBorder" Background="#F7F7F7" Padding="14">
    <DockPanel>
      <DockPanel DockPanel.Dock="Top" Margin="0,0,0,12">
        <Button x:Name="FlagEn" DockPanel.Dock="Right" Style="{StaticResource Flag}" ToolTip="English">
          <Canvas Width="22" Height="14" ClipToBounds="True">
            <Rectangle Width="22" Height="14" Fill="#012169"/>
            <Line X1="0" Y1="0" X2="22" Y2="14" Stroke="White" StrokeThickness="3"/>
            <Line X1="22" Y1="0" X2="0" Y2="14" Stroke="White" StrokeThickness="3"/>
            <Line X1="0" Y1="0" X2="22" Y2="14" Stroke="#C8102E" StrokeThickness="1"/>
            <Line X1="22" Y1="0" X2="0" Y2="14" Stroke="#C8102E" StrokeThickness="1"/>
            <Rectangle Canvas.Left="9" Width="4" Height="14" Fill="White"/>
            <Rectangle Canvas.Top="5" Width="22" Height="4" Fill="White"/>
            <Rectangle Canvas.Left="10" Width="2" Height="14" Fill="#C8102E"/>
            <Rectangle Canvas.Top="6" Width="22" Height="2" Fill="#C8102E"/>
          </Canvas>
        </Button>
        <Button x:Name="FlagDe" DockPanel.Dock="Right" Style="{StaticResource Flag}" ToolTip="Deutsch">
          <Grid Width="22" Height="14">
            <Grid.RowDefinitions>
              <RowDefinition/>
              <RowDefinition/>
              <RowDefinition/>
            </Grid.RowDefinitions>
            <Rectangle Grid.Row="0" Fill="#000000"/>
            <Rectangle Grid.Row="1" Fill="#DD0000"/>
            <Rectangle Grid.Row="2" Fill="#FFCE00"/>
          </Grid>
        </Button>
        <StackPanel>
          <TextBlock x:Name="TitleText" FontSize="22" FontWeight="SemiBold"/>
          <TextBlock x:Name="SubtitleText" Foreground="#555555" TextWrapping="Wrap"/>
        </StackPanel>
      </DockPanel>

      <DockPanel DockPanel.Dock="Bottom" Margin="0,12,0,0" LastChildFill="True">
        <Button x:Name="CloseButton" DockPanel.Dock="Right" Style="{StaticResource Action}"/>
        <Button x:Name="ApplyButton" DockPanel.Dock="Right" Style="{StaticResource Action}"/>
        <Button x:Name="CheckButton" DockPanel.Dock="Right" Style="{StaticResource Action}" IsDefault="True"/>
        <TextBlock x:Name="VerdictText" VerticalAlignment="Center" FontWeight="SemiBold" TextWrapping="Wrap"/>
      </DockPanel>

      <Grid>
        <Grid.RowDefinitions>
          <RowDefinition Height="Auto"/>
          <RowDefinition Height="Auto"/>
          <RowDefinition Height="Auto"/>
          <RowDefinition Height="*"/>
        </Grid.RowDefinitions>

        <Grid Grid.Row="0">
          <Grid.ColumnDefinitions>
            <ColumnDefinition Width="190"/>
            <ColumnDefinition Width="*"/>
            <ColumnDefinition Width="Auto"/>
            <ColumnDefinition Width="Auto"/>
          </Grid.ColumnDefinitions>
          <Grid.RowDefinitions>
            <RowDefinition Height="Auto"/>
            <RowDefinition Height="Auto"/>
            <RowDefinition Height="Auto"/>
            <RowDefinition Height="Auto"/>
          </Grid.RowDefinitions>
          <TextBlock x:Name="GameLabel" Grid.Row="0" Grid.Column="0" Style="{StaticResource Label}"/>
          <ComboBox x:Name="GameBox" Grid.Row="0" Grid.Column="1" IsEditable="True" Margin="0,2"/>
          <Button x:Name="GameBrowse" Grid.Row="0" Grid.Column="2" Style="{StaticResource Small}"/>
          <CheckBox x:Name="GameConfirm" Grid.Row="0" Grid.Column="3" VerticalAlignment="Center" Margin="10,0,0,0"/>
          <TextBlock x:Name="GameHint" Grid.Row="1" Grid.Column="1" Grid.ColumnSpan="3" Foreground="#555555" Margin="0,0,0,6" TextTrimming="CharacterEllipsis"/>
          <TextBlock x:Name="DlcLabel" Grid.Row="2" Grid.Column="0" Style="{StaticResource Label}"/>
          <TextBox x:Name="DlcBox" Grid.Row="2" Grid.Column="1" Margin="0,2" VerticalContentAlignment="Center"/>
          <Button x:Name="DlcBrowse" Grid.Row="2" Grid.Column="2" Style="{StaticResource Small}"/>
          <TextBlock x:Name="WorkLabel" Grid.Row="3" Grid.Column="0" Style="{StaticResource Label}"/>
          <TextBox x:Name="WorkBox" Grid.Row="3" Grid.Column="1" Margin="0,2" VerticalContentAlignment="Center"/>
          <Button x:Name="WorkBrowse" Grid.Row="3" Grid.Column="2" Style="{StaticResource Small}"/>
        </Grid>

        <GroupBox x:Name="ToolsGroup" Grid.Row="1" Margin="0,12,0,0" Padding="6">
          <Grid>
            <Grid.ColumnDefinitions>
              <ColumnDefinition Width="200"/>
              <ColumnDefinition Width="20"/>
              <ColumnDefinition Width="100"/>
              <ColumnDefinition Width="*"/>
              <ColumnDefinition Width="170"/>
              <ColumnDefinition Width="Auto"/>
            </Grid.ColumnDefinitions>
            <Grid.RowDefinitions>
              <RowDefinition Height="Auto"/>
              <RowDefinition Height="Auto"/>
              <RowDefinition Height="Auto"/>
              <RowDefinition Height="Auto"/>
              <RowDefinition Height="Auto"/>
              <RowDefinition Height="Auto"/>
            </Grid.RowDefinitions>
            <TextBlock x:Name="ToolNamePython" Grid.Row="0" Grid.Column="0" Style="{StaticResource Cell}" FontWeight="SemiBold"/>
            <Ellipse x:Name="ToolDotPython" Grid.Row="0" Grid.Column="1" Width="11" Height="11" Fill="#BBBBBB"/>
            <TextBlock x:Name="ToolStatePython" Grid.Row="0" Grid.Column="2" Style="{StaticResource Cell}"/>
            <TextBlock x:Name="ToolDetailPython" Grid.Row="0" Grid.Column="3" Style="{StaticResource Cell}" Foreground="#444444"/>
            <TextBlock x:Name="ToolChoicePython" Grid.Row="0" Grid.Column="4" Style="{StaticResource Cell}" Foreground="#555555"/>
            <Button x:Name="ToolButtonPython" Grid.Row="0" Grid.Column="5" Style="{StaticResource Small}"/>
            <TextBlock x:Name="ToolNamePackages" Grid.Row="1" Grid.Column="0" Style="{StaticResource Cell}" FontWeight="SemiBold"/>
            <Ellipse x:Name="ToolDotPackages" Grid.Row="1" Grid.Column="1" Width="11" Height="11" Fill="#BBBBBB"/>
            <TextBlock x:Name="ToolStatePackages" Grid.Row="1" Grid.Column="2" Style="{StaticResource Cell}"/>
            <TextBlock x:Name="ToolDetailPackages" Grid.Row="1" Grid.Column="3" Style="{StaticResource Cell}" Foreground="#444444"/>
            <TextBlock x:Name="ToolChoicePackages" Grid.Row="1" Grid.Column="4" Style="{StaticResource Cell}" Foreground="#555555"/>
            <Button x:Name="ToolButtonPackages" Grid.Row="1" Grid.Column="5" Style="{StaticResource Small}"/>
            <TextBlock x:Name="ToolNameFfmpeg" Grid.Row="2" Grid.Column="0" Style="{StaticResource Cell}" FontWeight="SemiBold"/>
            <Ellipse x:Name="ToolDotFfmpeg" Grid.Row="2" Grid.Column="1" Width="11" Height="11" Fill="#BBBBBB"/>
            <TextBlock x:Name="ToolStateFfmpeg" Grid.Row="2" Grid.Column="2" Style="{StaticResource Cell}"/>
            <TextBlock x:Name="ToolDetailFfmpeg" Grid.Row="2" Grid.Column="3" Style="{StaticResource Cell}" Foreground="#444444"/>
            <TextBlock x:Name="ToolChoiceFfmpeg" Grid.Row="2" Grid.Column="4" Style="{StaticResource Cell}" Foreground="#555555"/>
            <Button x:Name="ToolButtonFfmpeg" Grid.Row="2" Grid.Column="5" Style="{StaticResource Small}"/>
            <TextBlock x:Name="ToolNameSteamless" Grid.Row="3" Grid.Column="0" Style="{StaticResource Cell}" FontWeight="SemiBold"/>
            <Ellipse x:Name="ToolDotSteamless" Grid.Row="3" Grid.Column="1" Width="11" Height="11" Fill="#BBBBBB"/>
            <TextBlock x:Name="ToolStateSteamless" Grid.Row="3" Grid.Column="2" Style="{StaticResource Cell}"/>
            <TextBlock x:Name="ToolDetailSteamless" Grid.Row="3" Grid.Column="3" Style="{StaticResource Cell}" Foreground="#444444"/>
            <TextBlock x:Name="ToolChoiceSteamless" Grid.Row="3" Grid.Column="4" Style="{StaticResource Cell}" Foreground="#555555"/>
            <Button x:Name="ToolButtonSteamless" Grid.Row="3" Grid.Column="5" Style="{StaticResource Small}"/>
            <TextBlock x:Name="ToolNameRadVideo" Grid.Row="4" Grid.Column="0" Style="{StaticResource Cell}" FontWeight="SemiBold"/>
            <Ellipse x:Name="ToolDotRadVideo" Grid.Row="4" Grid.Column="1" Width="11" Height="11" Fill="#BBBBBB"/>
            <TextBlock x:Name="ToolStateRadVideo" Grid.Row="4" Grid.Column="2" Style="{StaticResource Cell}"/>
            <TextBlock x:Name="ToolDetailRadVideo" Grid.Row="4" Grid.Column="3" Style="{StaticResource Cell}" Foreground="#444444"/>
            <TextBlock x:Name="ToolChoiceRadVideo" Grid.Row="4" Grid.Column="4" Style="{StaticResource Cell}" Foreground="#555555"/>
            <Button x:Name="ToolButtonRadVideo" Grid.Row="4" Grid.Column="5" Style="{StaticResource Small}"/>
            <TextBlock x:Name="ToolNameModLoader" Grid.Row="5" Grid.Column="0" Style="{StaticResource Cell}" FontWeight="SemiBold"/>
            <Ellipse x:Name="ToolDotModLoader" Grid.Row="5" Grid.Column="1" Width="11" Height="11" Fill="#BBBBBB"/>
            <TextBlock x:Name="ToolStateModLoader" Grid.Row="5" Grid.Column="2" Style="{StaticResource Cell}"/>
            <TextBlock x:Name="ToolDetailModLoader" Grid.Row="5" Grid.Column="3" Style="{StaticResource Cell}" Foreground="#444444"/>
            <TextBlock x:Name="ToolChoiceModLoader" Grid.Row="5" Grid.Column="4" Style="{StaticResource Cell}" Foreground="#555555"/>
            <Button x:Name="ToolButtonModLoader" Grid.Row="5" Grid.Column="5" Style="{StaticResource Small}"/>
          </Grid>
        </GroupBox>

        <StackPanel Grid.Row="2" Margin="0,12,0,0">
          <ProgressBar x:Name="Progress" Height="16" Minimum="0" Maximum="100"/>
          <TextBlock x:Name="ProgressText" Foreground="#444444" Margin="0,4,0,0" TextTrimming="CharacterEllipsis"/>
        </StackPanel>

        <Grid Grid.Row="3" Margin="0,10,0,0">
          <Grid.ColumnDefinitions>
            <ColumnDefinition Width="5*"/>
            <ColumnDefinition Width="6*"/>
          </Grid.ColumnDefinitions>
          <GroupBox x:Name="LogGroup" Grid.Column="0" Margin="0,0,6,0" Padding="4">
            <TextBox x:Name="LogBox" IsReadOnly="True" FontFamily="Consolas" FontSize="11.5" TextWrapping="NoWrap"
                     VerticalScrollBarVisibility="Auto" HorizontalScrollBarVisibility="Auto" Background="White"/>
          </GroupBox>
          <GroupBox x:Name="SummaryGroup" Grid.Column="1" Margin="6,0,0,0" Padding="4">
            <ListView x:Name="SummaryList" FontSize="12">
              <ListView.ItemContainerStyle>
                <Style TargetType="ListViewItem">
                  <Setter Property="Foreground" Value="{Binding Brush}"/>
                  <Setter Property="ToolTip" Value="{Binding Detail}"/>
                </Style>
              </ListView.ItemContainerStyle>
              <ListView.View>
                <GridView>
                  <GridViewColumn Width="190" DisplayMemberBinding="{Binding Item}"/>
                  <GridViewColumn Width="80" DisplayMemberBinding="{Binding StateText}"/>
                  <GridViewColumn Width="900" DisplayMemberBinding="{Binding Detail}"/>
                </GridView>
              </ListView.View>
            </ListView>
          </GroupBox>
        </Grid>
      </Grid>
    </DockPanel>
  </Border>
</Window>
'@

function New-GuiWindow {
    $Window = [System.Windows.Markup.XamlReader]::Parse($XamlText)
    foreach ($Match in [regex]::Matches($XamlText, 'x:Name="(\w+)"')) {
        $Name = $Match.Groups[1].Value
        $Script:Controls[$Name] = $Window.FindName($Name)
    }
    $Script:Controls.SummaryList.ItemsSource = $Script:SummaryRows
    return $Window
}

# ---- language -----------------------------------------------------------------------------------------------------
function Get-GuiDefaultLanguage {
    if ($Language) { return $Language }
    if ((Get-UICulture).TwoLetterISOLanguageName -eq 'de') { return 'de' }
    return 'en'
}

function Set-GuiLanguage {
    # all window texts in the chosen language; nothing is saved
    param([string]$Code)
    $Script:Lang = $Code
    $Controls = $Script:Controls
    $Controls.TitleText.Text = '{0} {1}' -f (Get-GuiText 'Title'), (Get-GuiEngineVersion)
    $Controls.SubtitleText.Text = Get-GuiText 'Subtitle'
    foreach ($Name in 'GameLabel', 'DlcLabel', 'WorkLabel') { $Controls[$Name].Text = Get-GuiText $Name }
    $Controls.GameConfirm.Content = Get-GuiText 'GameConfirm'
    foreach ($Name in 'GameBrowse', 'DlcBrowse', 'WorkBrowse') { $Controls[$Name].Content = Get-GuiText 'Browse' }
    $Controls.ToolsGroup.Header = Get-GuiText 'ToolsHeader'
    $Controls.LogGroup.Header = Get-GuiText 'LogHeader'
    $Controls.SummaryGroup.Header = Get-GuiText 'SummaryHeader'
    $Columns = $Controls.SummaryList.View.Columns
    $Columns[0].Header = Get-GuiText 'ColItem'
    $Columns[1].Header = Get-GuiText 'ColState'
    $Columns[2].Header = Get-GuiText 'ColDetail'
    $Controls.CheckButton.Content = Get-GuiText 'Check'
    $Controls.ApplyButton.Content = Get-GuiText 'Apply'
    $Controls.CloseButton.Content = Get-GuiText 'Close'
    foreach ($Key in $ToolKeys) { Update-GuiToolLabels -Key $Key }
    foreach ($Row in $Script:SummaryRows) { $Row.StateText = Get-GuiText ('State.' + $Row.State) }
    $Controls.SummaryList.Items.Refresh()
    Update-GuiFlags
    Write-GuiLog ('language {0}' -f $Code) -Level VERBOSE
}

function Update-GuiFlags {
    $Active = Get-GuiBrush 'Green'
    $Inactive = [System.Windows.Media.Brushes]::Transparent
    $Script:Controls.FlagDe.BorderBrush = if ($Script:Lang -eq 'de') { $Active } else { $Inactive }
    $Script:Controls.FlagEn.BorderBrush = if ($Script:Lang -eq 'en') { $Active } else { $Inactive }
}

function Get-GuiEngineVersion {
    # the converter version, read from the engine file (no second copy of the number here)
    $Match = Select-String -LiteralPath $EnginePath -Pattern "^\`$ConverterVersion = '([^']+)'" | Select-Object -First 1
    if (!$Match) { return '' }
    return $Match.Matches[0].Groups[1].Value
}

# ---- tool rows ----------------------------------------------------------------------------------------------------
function Get-GuiToolKey {
    # the engine's summary row item -> tool key of the window, '' for other rows
    param([string]$Item)
    switch -Regex ($Item) {
        '^Python$' { return 'Python' }
        '^Python packages$' { return 'Packages' }
        '^ffmpeg$' { return 'Ffmpeg' }
        '^Steamless( \(for .+\))?$' { return 'Steamless' }
        '^RAD Video Tools' { return 'RadVideo' }
        '^ModLoader$' { return 'ModLoader' }
    }
    return ''
}

function Update-GuiToolLabels {
    param([string]$Key)
    $Controls = $Script:Controls
    $Controls['ToolName' + $Key].Text = Get-GuiText ('Tool.' + $Key)
    $Controls['ToolButton' + $Key].Content = Get-GuiText 'ToolButton'
    $State = if ($Script:ToolStates.ContainsKey($Key)) { $Script:ToolStates[$Key] } else { 'none' }
    $Controls['ToolState' + $Key].Text = Get-GuiText ('State.' + $State)
    $Controls['ToolChoice' + $Key].Text = Get-GuiChoiceText -Key $Key
}

function Get-GuiChoiceText {
    param([string]$Key)
    if (!$Script:ToolChoices.ContainsKey($Key)) { return (Get-GuiText 'ChoiceAsk') }
    $Choice = [string]$Script:ToolChoices[$Key]
    if ($Choice -eq 'install') { return (Get-GuiText 'ChoiceInstall') }
    if ($Choice -eq 'skip') { return (Get-GuiText 'ChoiceSkip') }
    return ('{0}: {1}' -f (Get-GuiText 'ChoicePath'), (Split-Path -Leaf ($Choice -replace '^path:', '')))
}

function Set-GuiToolRow {
    param([string]$Key, [pscustomobject]$Row)
    $Controls = $Script:Controls
    $Script:ToolStates[$Key] = $Row.State
    $Brush = Get-GuiBrush $Row.Color
    $Controls['ToolDot' + $Key].Fill = $Brush
    $Controls['ToolState' + $Key].Text = Get-GuiText ('State.' + $Row.State)
    $Controls['ToolState' + $Key].Foreground = $Brush
    $Controls['ToolDetail' + $Key].Text = $Row.Detail
    $Controls['ToolDetail' + $Key].ToolTip = $Row.Detail
}

function Reset-GuiToolRows {
    $Script:ToolStates = @{}
    foreach ($Key in $ToolKeys) {
        $Script:Controls['ToolDot' + $Key].Fill = Get-GuiBrush 'Gray'
        $Script:Controls['ToolDetail' + $Key].Text = ''
        $Script:Controls['ToolState' + $Key].Foreground = Get-GuiBrush 'Gray'
        Update-GuiToolLabels -Key $Key
    }
}

function Show-GuiToolMenu {
    # the "Install / Path" button of a row: what Apply does for this tool
    param([string]$Key)
    $Button = $Script:Controls['ToolButton' + $Key]
    $Menu = New-Object System.Windows.Controls.ContextMenu
    foreach ($Entry in @(@('MenuInstall', 'install'), @('MenuPath', 'path'), @('MenuSkip', 'skip'), @('MenuAsk', 'ask'))) {
        $MenuItem = New-Object System.Windows.Controls.MenuItem
        $MenuItem.Header = Get-GuiText $Entry[0]
        $MenuItem.Tag = '{0}|{1}' -f $Key, $Entry[1]
        $MenuItem.Add_Click({ param($Control, $ClickData) Invoke-GuiSafe { Set-GuiToolChoice -Tag ([string]$Control.Tag) } })
        [void]$Menu.Items.Add($MenuItem)
    }
    $Menu.PlacementTarget = $Button
    $Menu.IsOpen = $true
}

function Set-GuiToolChoice {
    param([string]$Tag)
    $Key, $Action = $Tag.Split('|')
    switch ($Action) {
        'ask' { $Script:ToolChoices.Remove($Key) }
        'path' {
            $Path = Select-GuiFile -ExeName $ToolExeNames[$Key]
            if (!$Path) { return }
            $Script:ToolChoices[$Key] = 'path:' + $Path
        }
        default { $Script:ToolChoices[$Key] = $Action }
    }
    Write-GuiLog ('tool {0}: on Apply = {1}' -f $Key, $(if ($Script:ToolChoices.ContainsKey($Key)) { $Script:ToolChoices[$Key] } else { 'ask' }))
    Update-GuiToolLabels -Key $Key
}

# ---- folder and file dialogs ----------------------------------------------------------------------------------------
function Select-GuiFolder {
    param([string]$Start)
    $Dialog = New-Object System.Windows.Forms.FolderBrowserDialog
    if ($Start -and (Test-Path -LiteralPath $Start -PathType Container)) { $Dialog.SelectedPath = $Start }
    if ($Dialog.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { return '' }
    return $Dialog.SelectedPath
}

function Select-GuiFile {
    param([string]$ExeName)
    $Dialog = New-Object Microsoft.Win32.OpenFileDialog
    $Dialog.Filter = '{0}|{0}' -f $ExeName
    $Dialog.CheckFileExists = $true
    if (!$Dialog.ShowDialog()) { return '' }
    return $Dialog.FileName
}

# ---- background runs ------------------------------------------------------------------------------------------------
# runs inside its own runspace (handed over as the text of this script block, like YtDlp-Gui.ps1 does): loads the
# engine with -NoRun, sets the options as the engine's parameters, routes questions to the window through $Sync, then
# runs the same main function as the terminal
$RunnerScript = {
    param($EnginePath, $Mode, $Options, $Sync)
    $ErrorActionPreference = 'Stop'
    $ProgressPreference = 'SilentlyContinue'
    try {
        . $EnginePath -NoRun
        $Script:UiQueue = $Sync.Queue
        if ($Mode -eq 'discover') {
            $Found = @(Get-TruGameCandidates | ForEach-Object { [pscustomobject]@{ Source = $_.Source; Path = $_.Path; Detail = $_.Detail } })
            $Sync.Queue.Enqueue([pscustomobject]@{ Kind = 'games'; Data = $Found })
            return
        }
        foreach ($Name in @($Options.Parameters.Keys)) { Set-Variable -Name $Name -Value $Options.Parameters[$Name] }
        $Script:Interactive = $false
        $Script:PresetAnswers = $Options.Answers
        if ($Options.UseWindowQuestions) {
            $Script:AskHandler = {
                param([string]$Kind, [string]$Text, [bool]$DefaultYes)
                $Sync.Answer = $null
                $Sync.Question = [pscustomobject]@{ Kind = $Kind; Text = $Text; DefaultYes = $DefaultYes }
                while ($null -eq $Sync.Answer) { Start-Sleep -Milliseconds 200 }
                $Answer = $Sync.Answer
                $Sync.Question = $null
                $Sync.Answer = $null
                return $Answer
            }
        }
        $Code = Invoke-TruConverterMain
        $Sync.Queue.Enqueue([pscustomobject]@{ Kind = 'done'; Data = [pscustomobject]@{ ExitCode = [int]@($Code)[-1] } })
    }
    catch {
        $Sync.Queue.Enqueue([pscustomobject]@{ Kind = 'failed'; Data = [pscustomobject]@{ Message = $_.Exception.Message; Where = $_.ScriptStackTrace } })
    }
    finally {
        $Sync.Busy = $false
    }
}

function Start-GuiJob {
    # one background runspace per run; the window stays responsive
    param([string]$Mode, [hashtable]$Options)
    $Sync = [hashtable]::Synchronized(@{ Queue = (New-Object 'System.Collections.Concurrent.ConcurrentQueue[object]'); Busy = $true; Question = $null; Answer = $null })
    $Runspace = [runspacefactory]::CreateRunspace()
    $Runspace.ApartmentState = 'STA'
    $Runspace.ThreadOptions = 'ReuseThread'
    $Runspace.Open()
    $PowerShell = [powershell]::Create()
    $PowerShell.Runspace = $Runspace
    [void]$PowerShell.AddScript($RunnerScript.ToString()).AddArgument($EnginePath).AddArgument($Mode).AddArgument($Options).AddArgument($Sync)
    $Handle = $PowerShell.BeginInvoke()
    $Script:Sync = $Sync
    $Script:Job = [pscustomobject]@{ Mode = $Mode; PowerShell = $PowerShell; Runspace = $Runspace; Handle = $Handle; Sync = $Sync; Started = Get-Date }
    Write-GuiLog ('background {0} started' -f $Mode)
}

function Get-GuiRunOptions {
    param([bool]$ApplyRun)
    $Controls = $Script:Controls
    $Game = [string]$Controls.GameBox.Text
    $Confirmed = [bool]$Controls.GameConfirm.IsChecked -and $Game.Trim()
    $Parameters = @{ GameDir = $(if ($Confirmed) { $Game.Trim() } else { '' }); DlcDir = ([string]$Controls.DlcBox.Text).Trim(); WorkDir = ([string]$Controls.WorkBox.Text).Trim(); Apply = $ApplyRun; Yes = $false; GameSource = 'Any'; TestMock = $TestMock; Trace = [bool]$Trace }
    if ($VerbosePreference -eq 'Continue') { $Parameters['VerbosePreference'] = 'Continue' }
    if ($DebugPreference -eq 'Continue') { $Parameters['DebugPreference'] = 'Continue' }
    $Answers = @{}
    foreach ($Key in $Script:ToolChoices.Keys) { $Answers[$Key] = $Script:ToolChoices[$Key] }
    return @{ Parameters = $Parameters; Answers = $Answers; UseWindowQuestions = !$TestSnapshot }
}

function Start-GuiRun {
    param([bool]$ApplyRun)
    if ($Script:Job) { return }
    if ($ApplyRun -and !(Confirm-GuiApply)) { return }
    $Options = Get-GuiRunOptions -ApplyRun $ApplyRun
    Write-GuiLog ('run: apply {0}, game "{1}", dlc "{2}", work "{3}", answers {4}' -f $ApplyRun, $Options.Parameters.GameDir, $Options.Parameters.DlcDir, $Options.Parameters.WorkDir, (($Options.Answers.GetEnumerator() | ForEach-Object { '{0}={1}' -f $_.Key, $_.Value }) -join ', '))
    $Script:SummaryRows.Clear()
    Reset-GuiToolRows
    $Script:Controls.LogBox.Clear()
    if (!$Options.Parameters.GameDir) { Add-GuiLogLine (Get-GuiText 'GameUnconfirmed') }
    $Script:Controls.VerdictText.Text = ''
    $Script:Controls.Progress.Value = 0
    $Script:Controls.ProgressText.Text = Get-GuiText 'Running'
    Set-GuiBusy $true
    Start-GuiJob -Mode 'run' -Options $Options
}

function Confirm-GuiApply {
    $Answer = [System.Windows.MessageBox]::Show((Get-GuiText 'ApplyConfirm'), (Get-GuiText 'Title'), 'YesNo', 'Question', 'No')
    Write-GuiLog ('Apply confirmation: {0}' -f $Answer)
    return ($Answer -eq 'Yes')
}

function Set-GuiBusy {
    param([bool]$Busy)
    foreach ($Name in 'CheckButton', 'ApplyButton', 'GameBrowse', 'DlcBrowse', 'WorkBrowse', 'GameBox', 'GameConfirm', 'DlcBox', 'WorkBox') {
        $Script:Controls[$Name].IsEnabled = !$Busy
    }
    foreach ($Key in $ToolKeys) { $Script:Controls['ToolButton' + $Key].IsEnabled = !$Busy }
}

# ---- events from the engine -----------------------------------------------------------------------------------------
function Add-GuiLogLine {
    param([string]$Text)
    $Box = $Script:Controls.LogBox
    $Box.AppendText($Text + "`r`n")
    $Box.ScrollToEnd()
}

function Receive-GuiEvents {
    # timer: takes up to 400 events per tick from the queue of the running job
    if (!$Script:Sync) { return }
    $UiEvent = $null
    for ($Count = 0; $Count -lt 400; $Count++) {
        if (!$Script:Sync.Queue.TryDequeue([ref]$UiEvent)) { break }
        Invoke-GuiEvent -UiEvent $UiEvent
    }
    Invoke-GuiQuestion
    Complete-GuiJob
}

function Invoke-GuiEvent {
    param([pscustomobject]$UiEvent)
    switch ($UiEvent.Kind) {
        'log' { Add-GuiEngineLog -Data $UiEvent.Data }
        'row' { Add-GuiRow -Data $UiEvent.Data }
        'step' { Set-GuiStep -Data $UiEvent.Data }
        'progress' { Set-GuiSubProgress -Data $UiEvent.Data }
        'summary' { Set-GuiSummary -Data $UiEvent.Data }
        'games' { Set-GuiGames -Found @($UiEvent.Data) }
        'done' { $Script:LastExit = $UiEvent.Data.ExitCode }
        'failed' { Set-GuiFailed -Data $UiEvent.Data }
    }
}

function Add-GuiEngineLog {
    param([pscustomobject]$Data)
    if ($Data.Level -eq 'DEBUG' -and $DebugPreference -ne 'Continue') { return }
    if ($Data.Level -eq 'VERBOSE' -and $VerbosePreference -ne 'Continue') { return }
    $Prefix = if ($Data.Level -eq 'INFO') { '' } else { '[' + $Data.Level + '] ' }
    Add-GuiLogLine ($Prefix + $Data.Message)
}

function Add-GuiRow {
    param([pscustomobject]$Data)
    # BaseObject: a WPF binding needs the brush itself, not the PowerShell wrapper around a function result
    $Row = [pscustomobject]@{ Item = $Data.Item; State = $Data.State; StateText = (Get-GuiText ('State.' + $Data.State)); Detail = $Data.Detail; Brush = (Get-GuiBrush $Data.Color).PSObject.BaseObject }
    $Index = -1
    for ($Position = 0; $Position -lt $Script:SummaryRows.Count; $Position++) {
        if ($Script:SummaryRows[$Position].Item -eq $Data.Item) { $Index = $Position }
    }
    if ($Index -ge 0) { $Script:SummaryRows[$Index] = $Row } else { $Script:SummaryRows.Add($Row) }
    $Key = Get-GuiToolKey -Item $Data.Item
    if ($Key) { Set-GuiToolRow -Key $Key -Row $Data }
}

function Set-GuiStep {
    param([pscustomobject]$Data)
    $Script:StepPercent = [double]$Data.Percent
    $Script:StepSpan = 100.0 / [double]$Data.Total
    $Script:Controls.Progress.Value = $Script:StepPercent
    $Script:Controls.ProgressText.Text = '[{0}/{1}] {2}' -f $Data.Number, $Data.Total, $Data.Title
}

function Set-GuiSubProgress {
    param([pscustomobject]$Data)
    $Script:Controls.Progress.Value = [Math]::Min(100, $Script:StepPercent + $Script:StepSpan * [double]$Data.Percent / 100)
    $Script:Controls.ProgressText.Text = '{0}: {1}' -f $Data.Activity, $Data.Status
}

function Set-GuiSummary {
    param([pscustomobject]$Data)
    $Key = if ($Data.Missing) { 'VerdictMissing' } else { 'VerdictReady' }
    $Text = (Get-GuiText $Key) -f $Data.Ready, $Data.Missing, $Data.Warnings
    if ($Data.Stopped) { $Text += Get-GuiText 'Stopped' }
    $Script:Controls.VerdictText.Text = $Text
    $Script:Controls.VerdictText.Foreground = Get-GuiBrush $(if ($Data.Missing) { 'Red' } else { 'Green' })
    Write-GuiLog ('summary: exit {0}, ready {1}, missing {2}, warning {3}, engine log {4}' -f $Data.ExitCode, $Data.Ready, $Data.Missing, $Data.Warnings, $Data.LogFile)
}

function Set-GuiFailed {
    param([pscustomobject]$Data)
    $Text = (Get-GuiText 'Failed') -f $Data.Message
    Add-GuiLogLine ('[ERROR] ' + $Text)
    $Script:Controls.VerdictText.Text = $Text
    $Script:Controls.VerdictText.Foreground = Get-GuiBrush 'Red'
    Write-GuiLog ('background run failed: {0} {1}' -f $Data.Message, $Data.Where) -Level ERROR
}

function Set-GuiGames {
    # result of the search at start: the found installs fill the list, the first one is offered (not confirmed)
    param([object[]]$Found)
    $Controls = $Script:Controls
    foreach ($Game in $Found) { [void]$Controls.GameBox.Items.Add($Game.Path) }
    Write-GuiLog ('game search: {0} found' -f $Found.Count)
    if (!$Found.Count) {
        $Controls.GameHint.Text = Get-GuiText 'GameNone'
        return
    }
    $Controls.GameHint.Text = (Get-GuiText 'GameFound') -f (@($Found | ForEach-Object { '{0} ({1})' -f $_.Path, $_.Source }) -join '; ')
    if (!$GameDir) { $Controls.GameBox.Text = $Found[0].Path }
}

function Invoke-GuiQuestion {
    # a question of the engine (SHA-256, install choice, game folder) as a dialog; the background run waits for it
    $Sync = $Script:Sync
    if ($Script:Asking -or !$Sync.Question -or $null -ne $Sync.Answer) { return }
    $Script:Asking = $true
    try { $Sync.Answer = Get-GuiAnswer -Question $Sync.Question }
    finally { $Script:Asking = $false }
}

function Get-GuiAnswer {
    param([pscustomobject]$Question)
    $Title = Get-GuiText 'QuestionTitle'
    if ($Question.Kind -eq 'choice') {
        $Result = [System.Windows.MessageBox]::Show(((Get-GuiText 'ChoiceQuestion') -f $Question.Text), $Title, 'YesNoCancel', 'Question', 'Cancel')
        $Answer = switch ([string]$Result) { 'Yes' { 'install' } 'No' { 'skip' } default { 'stop' } }
        Write-GuiLog ('question "{0}" -> {1}' -f $Question.Text, $Answer)
        return $Answer
    }
    $Default = if ($Question.DefaultYes) { 'Yes' } else { 'No' }
    $Result = [System.Windows.MessageBox]::Show($Question.Text, $Title, 'YesNo', 'Question', $Default)
    Write-GuiLog ('question "{0}" -> {1}' -f $Question.Text, $Result)
    return ([string]$Result -eq 'Yes')
}

function Complete-GuiJob {
    # the background run has ended: collect its errors, free the runspace, enable the window again
    $Job = $Script:Job
    if (!$Job -or !$Job.Handle.IsCompleted -or !$Job.Sync.Queue.IsEmpty) { return }
    try { [void]$Job.PowerShell.EndInvoke($Job.Handle) }
    catch { Write-GuiLog ('background {0}: {1}' -f $Job.Mode, $_.Exception.Message) -Level ERROR }
    foreach ($Record in $Job.PowerShell.Streams.Error) { Write-GuiLog ('background {0} error: {1}' -f $Job.Mode, $Record) -Level ERROR }
    $Job.PowerShell.Dispose()
    $Job.Runspace.Dispose()
    $Script:Job = $null
    Write-GuiLog ('background {0} ended after {1:N1} s' -f $Job.Mode, ((Get-Date) - $Job.Started).TotalSeconds)
    Set-GuiBusy $false
    Complete-GuiRunEnd -Mode $Job.Mode
}

function Complete-GuiRunEnd {
    param([string]$Mode)
    if ($Mode -eq 'discover') {
        $Script:Controls.ProgressText.Text = Get-GuiText 'Idle'
        if ($AutoCheck) { Start-GuiRun -ApplyRun $false }
        return
    }
    $Script:Controls.Progress.Value = 100
    $Script:Controls.ProgressText.Text = (Get-GuiText 'Finished') -f $Script:LastExit
    if ($TestSnapshot -and !$Script:SnapshotDone) { Save-GuiSnapshotAndClose }
}

# ---- test snapshot --------------------------------------------------------------------------------------------------
function Save-GuiSnapshot {
    # an image of the window content only, rendered by WPF (nothing else of the screen)
    param([string]$Path)
    $Root = $Script:Controls.RootBorder
    $Root.UpdateLayout()
    $Bitmap = New-Object System.Windows.Media.Imaging.RenderTargetBitmap ([int]$Root.ActualWidth), ([int]$Root.ActualHeight), 96, 96, ([System.Windows.Media.PixelFormats]::Pbgra32)
    $Bitmap.Render($Root)
    $Encoder = New-Object System.Windows.Media.Imaging.PngBitmapEncoder
    $Encoder.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($Bitmap))
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Path) | Out-Null
    $Stream = [IO.File]::Create($Path)
    try { $Encoder.Save($Stream) }
    finally { $Stream.Dispose() }
    Write-GuiLog ('snapshot {0} ({1} x {2})' -f $Path, [int]$Root.ActualWidth, [int]$Root.ActualHeight)
}

function Save-GuiSnapshotAndClose {
    $Script:SnapshotDone = $true
    try { Save-GuiSnapshot -Path ([IO.Path]::GetFullPath($TestSnapshot)) }
    catch { Write-GuiLog ('snapshot failed: {0}' -f $_.Exception.Message) -Level ERROR }
    $Script:Window.Close()
}

# ---- window events --------------------------------------------------------------------------------------------------
function Invoke-GuiSafe {
    # every event handler runs through here: an error goes to the window log and the log box, the window stays open
    param([scriptblock]$Action)
    try { & $Action }
    catch {
        Write-GuiLog ('event error: {0} {1}' -f $_.Exception.Message, $_.ScriptStackTrace) -Level ERROR
        Add-GuiLogLine ('[ERROR] ' + $_.Exception.Message)
    }
}

function Confirm-GuiClose {
    # closing while a run is active: ask; the background pipeline is stopped, started programs are not ended
    param([System.ComponentModel.CancelEventArgs]$CloseData)
    if (!$Script:Job) { return }
    if (!$Script:SnapshotDone -and !(Confirm-GuiCloseBusy)) {
        $CloseData.Cancel = $true
        return
    }
    if ($Script:Sync.Question) { $Script:Sync.Answer = $false }
    Write-GuiLog ('background {0} still running: its pipeline is stopped (started programs keep running)' -f $Script:Job.Mode) -Level WARN
    [void]$Script:Job.PowerShell.BeginStop($null, $null)
}

function Confirm-GuiCloseBusy {
    $Answer = [System.Windows.MessageBox]::Show((Get-GuiText 'CloseBusy'), (Get-GuiText 'Title'), 'YesNo', 'Warning', 'No')
    Write-GuiLog ('close while running: {0}' -f $Answer)
    return ($Answer -eq 'Yes')
}

function Register-GuiEvents {
    $Controls = $Script:Controls
    $Controls.FlagDe.Add_Click({ Invoke-GuiSafe { Set-GuiLanguage 'de' } })
    $Controls.FlagEn.Add_Click({ Invoke-GuiSafe { Set-GuiLanguage 'en' } })
    $Controls.CheckButton.Add_Click({ Invoke-GuiSafe { Start-GuiRun -ApplyRun $false } })
    $Controls.ApplyButton.Add_Click({ Invoke-GuiSafe { Start-GuiRun -ApplyRun $true } })
    $Controls.CloseButton.Add_Click({ Invoke-GuiSafe { $Script:Window.Close() } })
    $Controls.GameBrowse.Add_Click({ Invoke-GuiSafe { Set-GuiFolderField -Field 'GameBox' -Confirm $true } })
    $Controls.DlcBrowse.Add_Click({ Invoke-GuiSafe { Set-GuiFolderField -Field 'DlcBox' -Confirm $false } })
    $Controls.WorkBrowse.Add_Click({ Invoke-GuiSafe { Set-GuiFolderField -Field 'WorkBox' -Confirm $false } })
    foreach ($Key in $ToolKeys) {
        $Controls['ToolButton' + $Key].Tag = $Key
        $Controls['ToolButton' + $Key].Add_Click({ param($Control, $ClickData) Invoke-GuiSafe { Show-GuiToolMenu -Key ([string]$Control.Tag) } })
    }
    $Script:Window.Add_Closing({ param($Control, $CloseData) Invoke-GuiSafe { Confirm-GuiClose -CloseData $CloseData } })
}

function Set-GuiFolderField {
    # a folder chosen in the dialog; for the game folder choosing counts as confirming
    param([string]$Field, [bool]$Confirm)
    $Box = $Script:Controls[$Field]
    $Path = Select-GuiFolder -Start ([string]$Box.Text)
    if (!$Path) { return }
    $Box.Text = $Path
    if ($Confirm) { $Script:Controls.GameConfirm.IsChecked = $true }
    Write-GuiLog ('{0} = {1}' -f $Field, $Path)
}

function Initialize-GuiFields {
    $Controls = $Script:Controls
    $Controls.DlcBox.Text = $DlcDir
    $Controls.WorkBox.Text = $WorkDir
    if ($GameDir) {
        $Controls.GameBox.Text = $GameDir
        $Controls.GameConfirm.IsChecked = $true
    }
}

function Start-GuiTimers {
    $Timer = New-Object System.Windows.Threading.DispatcherTimer
    $Timer.Interval = [TimeSpan]::FromMilliseconds(150)
    $Timer.Add_Tick({ Invoke-GuiSafe { Receive-GuiEvents } })
    $Timer.Start()
    $Script:EventTimer = $Timer
    if (!$TestSnapshot) { return }
    # tests: the window closes itself after 300 s at the latest, so that it never stays open
    $Guard = New-Object System.Windows.Threading.DispatcherTimer
    $Guard.Interval = [TimeSpan]::FromSeconds(300)
    $Guard.Add_Tick({ Invoke-GuiSafe { Write-GuiLog 'test guard: 300 s reached, window closes' -Level WARN; $Script:SnapshotDone = $true; $Script:Window.Close() } })
    $Guard.Start()
    $Script:GuardTimer = $Guard
}

# ---- main -----------------------------------------------------------------------------------------------------------
if ($NoWindow) { return }
if ($Trace) { Set-PSDebug -Trace 1 }
try {
    Open-GuiLog
    if (!(Test-Path -LiteralPath $EnginePath -PathType Leaf)) {
        [void][System.Windows.MessageBox]::Show(((Get-GuiText 'EngineMissing') -f $EnginePath), 'trudlcport converter')
        Write-GuiLog ('engine missing: {0}' -f $EnginePath) -Level ERROR
        return
    }
    $Script:Window = New-GuiWindow
    Set-GuiLanguage (Get-GuiDefaultLanguage)
    Initialize-GuiFields
    Reset-GuiToolRows
    Register-GuiEvents
    Start-GuiTimers
    $Script:Controls.ProgressText.Text = Get-GuiText 'Searching'
    Set-GuiBusy $true
    Start-GuiJob -Mode 'discover' -Options @{}
    [void]$Script:Window.ShowDialog()
    Write-GuiLog 'window closed'
}
finally {
    if ($Script:EventTimer) { $Script:EventTimer.Stop() }
    if ($Script:GuardTimer) { $Script:GuardTimer.Stop() }
    if ($Trace) { Set-PSDebug -Off }
    if ($Script:GuiLogFile) { Write-Host ('Window log: {0}' -f $Script:GuiLogFile) }
}
