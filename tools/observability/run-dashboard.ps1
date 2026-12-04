# TortoiseBots dashboard zero-setup: download the prebuilt
# tortoise-observability binary (no Go toolchain needed), wire it to the
# databases from mangosd.conf, enable module telemetry, and start it.
#
# Usage:
#   .\run-dashboard.ps1 [-MangosdConf C:\path\to\mangosd.conf] [-Tag v2026-10-07] [-AgentMapsDir C:\path\to\maps]
#
# Optional: -HttpHost 0.0.0.0 serves the dashboard on all interfaces (LAN); the default 127.0.0.1 keeps it local only.
# Optional: SESSION_SECRET keeps dashboard sessions across a restart; unset, the daemon generates a random key at startup.
param(
  [string]$MangosdConf = $env:MANGOSD_CONF,
  [string]$Tag = "",
  [int]$HttpPort = 8095,
  [int]$UdpPort = 9195,
  # What the daemon binds (127.0.0.1 = local only, its default; 0.0.0.0 = all
  # interfaces for LAN, put a firewall or reverse proxy in front).
  [string]$HttpHost = $env:HTTP_HOST,
  # Optional: the folder `turtle-agent map` writes its run maps into; enables the read-only Agent maps tab.
  [string]$AgentMapsDir = $env:TBDASH_AGENT_MAPS_DIR
)
$ErrorActionPreference = "Stop"
$Repo = "Sagiroth/TortoiseBots"
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$Bin = Join-Path $Here "tortoise-observability.exe"
$LogFile = Join-Path $Here "dashboard.log"

function Find-Conf {
  if ($MangosdConf -and (Test-Path $MangosdConf)) { return $MangosdConf }
  foreach ($c in @(
    ".\mangosd.conf",
    ".\etc\mangosd.conf",
    (Join-Path $Here "..\..\..\etc\mangosd.conf"),
    (Join-Path $Here "..\etc\mangosd.conf"),
    (Join-Path $Here "etc\mangosd.conf")
  )) {
    if (Test-Path $c) { return (Resolve-Path $c).Path }
  }
  throw "mangosd.conf not found (use -MangosdConf PATH)"
}

# "host;port;user;pass;db" from e.g. LoginDatabase.Info = "127.0.0.1;3306;mangos;mangos;tw_logon"
function Get-DbField($Key, $Index, $Conf) {
  $line = Get-Content $Conf | Where-Object { $_ -match "^\s*${Key}\s*=" } | Select-Object -Last 1
  if (-not $line) { return $null }
  $val = ($line -split "=", 2)[1].Trim().Trim('"')
  return ($val -split ";")[$Index]
}

function Resolve-Tag {
  if ($Tag) { return $Tag }
  # GitHub API directly: works on Windows PowerShell 5.1 (no
  # -SkipHttpErrorCheck, which is PS 7+ only) and on PS 7.
  try {
    $rel = Invoke-RestMethod "https://api.github.com/repos/${Repo}/releases/latest" -UseBasicParsing
    return $rel.tag_name
  } catch {
    throw "Failed to resolve latest release tag: $_"
  }
}

$Conf = Find-Conf
Write-Host "mangosd.conf: $Conf"

$WantTag = Resolve-Tag
Write-Host "release: $WantTag"
$HaveTag = ""
if (Test-Path "$Bin.tag") { $HaveTag = (Get-Content "$Bin.tag" -Raw).Trim() }
if ((-not (Test-Path $Bin)) -or ($HaveTag -ne $WantTag)) {
  # Probe first: a running .exe is locked by the OS and cannot be replaced.
  # Updating requires stopping the dashboard first.
  try {
    Invoke-WebRequest "http://127.0.0.1:${HttpPort}/metrics" -TimeoutSec 2 -UseBasicParsing | Out-Null
    Write-Host "dashboard already running at http://localhost:${HttpPort}/dashboard"
    Write-Host "stop it first to update the binary."
    exit 0
  } catch { }
  Write-Host "downloading tortoise-observability $WantTag ..."
  $base = "https://github.com/${Repo}/releases/download/${WantTag}"
  Invoke-WebRequest "$base/tortoise-observability-windows-amd64.exe" -OutFile "$Bin.new" -UseBasicParsing
  try {
    Invoke-WebRequest "$base/tortoise-observability-sha256.txt" -OutFile "$Bin.sha256" -UseBasicParsing
  } catch {
    Remove-Item "$Bin.new", "$Bin.sha256" -Force -ErrorAction SilentlyContinue
    throw "no checksum published for $WantTag: refusing to install"
  }
  $line = Get-Content "$Bin.sha256" | Where-Object { $_ -match 'tortoise-observability-windows-amd64\.exe$' } | Select-Object -First 1
  $want = if ($line) { ($line -split '\s+')[0].ToLower() } else { "" }
  $have = (Get-FileHash "$Bin.new" -Algorithm SHA256).Hash.ToLower()
  if (-not $want -or $want -ne $have) {
    Remove-Item "$Bin.new", "$Bin.sha256" -Force -ErrorAction SilentlyContinue
    throw "checksum mismatch for $WantTag: refusing to install"
  }
  Remove-Item "$Bin.sha256" -Force
  Move-Item "$Bin.new" $Bin -Force
  Set-Content "$Bin.tag" $WantTag -NoNewline
} else {
  Write-Host "binary up to date ($WantTag)"
}

$Host_ = Get-DbField "LoginDatabase.Info" 0 $Conf
if (-not $Host_) { $Host_ = "127.0.0.1" }
$Port = Get-DbField "LoginDatabase.Info" 1 $Conf
if (-not $Port) { $Port = "3306" }
$User = Get-DbField "LoginDatabase.Info" 2 $Conf
if (-not $User) { $User = "mangos" }
$Pass = Get-DbField "LoginDatabase.Info" 3 $Conf
if ($null -eq $Pass) { $Pass = "mangos" }
$LoginDb = Get-DbField "LoginDatabase.Info" 4 $Conf
if (-not $LoginDb) { $LoginDb = "tw_logon" }
$CharDb = Get-DbField "CharacterDatabase.Info" 4 $Conf
if (-not $CharDb) { $CharDb = "tw_char" }
$WorldDb = Get-DbField "WorldDatabase.Info" 4 $Conf
if (-not $WorldDb) { $WorldDb = "tw_world" }

# DBC dir next to DataDir in mangosd.conf (talent trees need it).
$DbcDir = ""
$dataLine = Get-Content $Conf | Where-Object { $_ -match "^\s*DataDir\s*=" } | Select-Object -Last 1
if ($dataLine) {
  $dataDir = ($dataLine -split "=", 2)[1].Trim().Trim('"')
  $confDir = Split-Path -Parent $Conf
  if ([System.IO.Path]::IsPathRooted($dataDir)) { $cand = Join-Path $dataDir "dbc" }
  else { $cand = Join-Path $confDir (Join-Path $dataDir "dbc") }
  if (Test-Path $cand) { $DbcDir = (Resolve-Path $cand).Path }
}

function Set-ConfLine($File, $Key, $Value) {
  $lines = Get-Content $File
  $pat = "^\s*${Key}\s*="
  if ($lines -match $pat) {
    $lines = $lines | ForEach-Object { if ($_ -match $pat) { "${Key} = ${Value}" } else { $_ } }
  } else {
    $lines += "${Key} = ${Value}"
  }
  Set-Content $File $lines
}

$AiConf = Join-Path (Split-Path -Parent $Conf) "aiplayerbot.conf"
if (Test-Path $AiConf) {
  Set-ConfLine $AiConf "AiPlayerbot.Observability" "1"
  Set-ConfLine $AiConf "AiPlayerbot.ObservabilityPort" "$UdpPort"
  Write-Host "telemetry enabled in $AiConf (restart mangosd to apply)"
} else {
  Write-Warning "$AiConf not found; set AiPlayerbot.Observability = 1 yourself"
}

# A health probe against a specific bind address must target that address;
# 0.0.0.0 (all interfaces) and the unset default answer on 127.0.0.1.
$ProbeHost = if ($HttpHost -and $HttpHost -ne "0.0.0.0" -and $HttpHost -ne "localhost") { $HttpHost } else { "127.0.0.1" }

try {
  Invoke-WebRequest "http://${ProbeHost}:${HttpPort}/metrics" -TimeoutSec 2 -UseBasicParsing | Out-Null
  Write-Host "dashboard already running at http://localhost:${HttpPort}/dashboard"
  exit 0
} catch { }

$env:DB_HOST = $Host_
$env:DB_PORT = $Port
$env:DB_USER = $User
$env:DB_PASSWORD = $Pass
$env:DB_LOGIN = $LoginDb
$env:DB_CHAR = $CharDb
$env:DB_WORLD = $WorldDb
$env:HTTP_PORT = "$HttpPort"
$env:UDP_PORT = "$UdpPort"
$env:UDP_HOST = "127.0.0.1"
if ($HttpHost) { $env:HTTP_HOST = $HttpHost }
if ($DbcDir) { $env:DBC_DIR = $DbcDir }
$iconDir = if ($env:ICON_CACHE_DIR) { $env:ICON_CACHE_DIR } else { Join-Path $Here ".icon-cache" }
New-Item -ItemType Directory -Force -Path $iconDir | Out-Null
$env:ICON_CACHE_DIR = $iconDir
if ($AgentMapsDir) { $env:TBDASH_AGENT_MAPS_DIR = $AgentMapsDir }

if (-not (Test-Path (Join-Path $Here "maps\*.webp"))) {
  Write-Host "note: no zone maps in $(Join-Path $Here 'maps'); generate them from your client: python $(Join-Path $Here 'scripts\gen_zone_maps.py') --data `"<WoW>\Data`""
}

Write-Host "starting dashboard (logs: $LogFile) ..."
# stdout and stderr need separate files: one path for both throws
# IOException (both streams open it with exclusive write access).
$ErrFile = Join-Path $Here "dashboard.err.log"
$proc = Start-Process -FilePath $Bin -RedirectStandardOutput $LogFile -RedirectStandardError $ErrFile -PassThru
Start-Sleep -Seconds 2
try {
  Invoke-WebRequest "http://${ProbeHost}:${HttpPort}/metrics" -TimeoutSec 3 -UseBasicParsing | Out-Null
  Write-Host "dashboard up at http://localhost:${HttpPort}/dashboard"
} catch {
  Write-Error "start failed; see $LogFile and $ErrFile"
  exit 1
}
