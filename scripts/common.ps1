# Shared helpers for setup.ps1, build.ps1 and doctor.ps1.
# Keep this file ASCII-only: Windows PowerShell 5.1 reads BOM-less files as ANSI.

$script:Root         = Split-Path -Parent $PSScriptRoot
$script:ToolsDir     = Join-Path $Root "tools"
$script:DownloadsDir = Join-Path $ToolsDir ".downloads"
$script:CacheDir     = Join-Path $Root ".cache"
$script:VersionsFile = Join-Path $PSScriptRoot "versions.json"
$script:MarkerName   = ".installed-version"

function Write-Info($Message) { Write-Host "[INFO] $Message" -ForegroundColor Cyan }
function Write-Ok($Message)   { Write-Host "[OK] $Message" -ForegroundColor Green }
function Write-Warn($Message) { Write-Host "[WARN] $Message" -ForegroundColor Yellow }
function Write-Err($Message)  { Write-Host "[ERROR] $Message" -ForegroundColor Red }

# Returns "x64" or "arm64" for the machine, not for the current process:
# an emulated x64 PowerShell on an ARM64 machine still reports arm64.
function Get-HostArch {
    $raw = $null
    try {
        $key = "HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment"
        $raw = (Get-ItemProperty -Path $key -Name PROCESSOR_ARCHITECTURE -ErrorAction Stop).PROCESSOR_ARCHITECTURE
    } catch {}
    if (-not $raw) { $raw = $env:PROCESSOR_ARCHITEW6432 }
    if (-not $raw) { $raw = $env:PROCESSOR_ARCHITECTURE }

    switch ("$raw".ToUpperInvariant()) {
        "AMD64" { return "x64" }
        "ARM64" { return "arm64" }
        default { throw "Unsupported processor architecture '$raw' (x64 and ARM64 only)." }
    }
}

# Reads versions.json and returns one object per tool, resolved for $Arch.
function Get-ToolSpecs([string]$Arch) {
    if (-not (Test-Path $VersionsFile)) { throw "Missing $VersionsFile" }
    $json = Get-Content -Raw -Path $VersionsFile | ConvertFrom-Json

    foreach ($prop in $json.tools.PSObject.Properties) {
        $t = $prop.Value
        $dl = $t.downloads.$Arch
        if (-not $dl) { throw "versions.json: tool '$($prop.Name)' has no download for $Arch" }
        if ($dl.sha256 -notmatch '^[0-9a-fA-F]{64}$') {
            throw "versions.json: tool '$($prop.Name)' ($Arch) has an invalid sha256"
        }
        $url = $dl.url.Replace("{version}", $t.version)
        $dir = Join-Path $ToolsDir $prop.Name
        [pscustomobject]@{
            Name        = $prop.Name
            Version     = [string]$t.version
            Required    = [bool]$t.required
            Arch        = $Arch
            Url         = $url
            Sha256      = $dl.sha256.ToLowerInvariant()
            FileName    = [System.IO.Path]::GetFileName(([uri]$url).AbsolutePath)
            Dir         = $dir
            Exe         = Join-Path $dir ($t.exe -replace '/', '\')
            VersionArgs = @($t.versionArgs)
            Marker      = Join-Path $dir $MarkerName
            MarkerValue = "$($t.version) $Arch"
        }
    }
}

function Test-ToolInstalled($Spec) {
    if (-not (Test-Path $Spec.Exe)) { return $false }
    if (-not (Test-Path $Spec.Marker)) { return $false }
    return ((Get-Content -Raw $Spec.Marker).Trim() -eq $Spec.MarkerValue)
}

function Format-Size([long]$Bytes) {
    if ($Bytes -ge 1GB) { return ("{0:N1} GB" -f ($Bytes / 1GB)) }
    if ($Bytes -ge 1MB) { return ("{0:N1} MB" -f ($Bytes / 1MB)) }
    return ("{0:N0} KB" -f ($Bytes / 1KB))
}
