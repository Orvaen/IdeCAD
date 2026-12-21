# Diagnoses the development environment. Exit code 1 if any check fails.
#
#   doctor.ps1            run every check
#   doctor.ps1 -Offline   skip the network checks

[CmdletBinding()]
param([switch]$Offline)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common.ps1")

$script:Fails = 0
$script:Warns = 0

function Report([string]$Status, [string]$Name, [string]$Detail, [string]$Hint) {
    $color = switch ($Status) { "PASS" { "Green" } "WARN" { "Yellow" } "FAIL" { "Red" } default { "Gray" } }
    if ($Status -eq "FAIL") { $script:Fails++ }
    if ($Status -eq "WARN") { $script:Warns++ }
    Write-Host ("  [{0}] " -f $Status) -ForegroundColor $color -NoNewline
    Write-Host ("{0,-22} {1}" -f $Name, $Detail)
    if ($Hint -and $Status -ne "PASS") { Write-Host ("         -> {0}" -f $Hint) -ForegroundColor DarkGray }
}

Write-Host ""
Write-Host "System" -ForegroundColor White

$os = [Environment]::OSVersion.Version
if ($os.Major -ge 10) { Report PASS "Windows" "$os" } else { Report FAIL "Windows" "$os" "Windows 10 or later is required." }

$arch = $null
try {
    $arch = Get-HostArch
    Report PASS "Architecture" "$arch (process: $env:PROCESSOR_ARCHITECTURE)"
} catch {
    Report FAIL "Architecture" $_.Exception.Message
}

$psv = $PSVersionTable.PSVersion
if ($psv -ge [version]"5.1") { Report PASS "PowerShell" "$psv" } else { Report FAIL "PowerShell" "$psv" "PowerShell 5.1 or later is required." }

$tls = [enum]::GetNames([Net.SecurityProtocolType]) -contains "Tls12"
if ($tls) { Report PASS "TLS 1.2" "available" } else { Report FAIL "TLS 1.2" "not available" "Install .NET Framework 4.5 or later." }

Write-Host ""
Write-Host "Project" -ForegroundColor White

Report PASS "Root" $Root
if ($Root.Length -gt 100) {
    Report WARN "Path length" "$($Root.Length) characters" "Deep toolchain files may exceed the 260-character limit. Move the project closer to the drive root."
} else {
    Report PASS "Path length" "$($Root.Length) characters"
}

try {
    $drive = New-Object System.IO.DriveInfo ([System.IO.Path]::GetPathRoot($Root))
    $free = $drive.AvailableFreeSpace
    if ($free -lt 2GB) {
        Report WARN "Free disk space" (Format-Size $free) "The full toolchain needs about 1.5 GB once extracted."
    } else {
        Report PASS "Free disk space" (Format-Size $free)
    }
} catch {
    Report WARN "Free disk space" "could not be read"
}

try {
    $probe = Join-Path $Root ".doctor-write-test"
    Set-Content -Path $probe -Value "x"
    Remove-Item $probe -Force
    Report PASS "Write access" "ok"
} catch {
    Report FAIL "Write access" "cannot write in the project folder" $_.Exception.Message
}

$srcDir = Join-Path $Root "src"
if (Test-Path $srcDir) {
    $count = @(Get-ChildItem $srcDir -Recurse -File | Where-Object { ".cpp", ".cc", ".cxx", ".c" -contains $_.Extension.ToLowerInvariant() }).Count
    if ($count -gt 0) { Report PASS "Sources" "$count file(s) in src\" }
    else { Report FAIL "Sources" "no C/C++ file in src\" "build.bat needs at least one source file, e.g. src\main.cpp." }
} else {
    Report FAIL "Sources" "src\ folder not found" "build.bat compiles every .cpp/.c file under src\."
}

Write-Host ""
Write-Host "Toolchain (versions.json)" -ForegroundColor White

$specs = @()
if ($arch) {
    try {
        $specs = @(Get-ToolSpecs $arch)
        Report PASS "versions.json" "$($specs.Count) tool(s) defined for $arch"
    } catch {
        Report FAIL "versions.json" $_.Exception.Message
    }
}

foreach ($spec in $specs) {
    $want = "$($spec.Name) $($spec.Version)"
    $installHint = if ($spec.Required) { "Run scripts\setup.bat" } else { "Optional. Run scripts\setup.bat -Tools $($spec.Name)" }

    if (-not (Test-Path $spec.Exe)) {
        $status = if ($spec.Required) { "FAIL" } else { "INFO" }
        Report $status $spec.Name "not installed (wanted $($spec.Version))" $installHint
        continue
    }

    $output = ""
    $ran = $false
    try {
        $output = (& $spec.Exe @($spec.VersionArgs) 2>&1 | Out-String).Trim()
        $ran = ($LASTEXITCODE -eq 0)
    } catch {
        $output = $_.Exception.Message
    }

    if (-not $ran) {
        Report FAIL $spec.Name "installed but does not run: $output" "Run scripts\setup.bat -Tools $($spec.Name) -Force"
    } elseif ($output -notmatch ([regex]::Escape($spec.Version) + '(?![\d.])')) {
        Report WARN $spec.Name "reports '$output', versions.json wants $($spec.Version)" "Run scripts\setup.bat -Tools $($spec.Name)"
    } elseif (-not (Test-ToolInstalled $spec)) {
        Report WARN $spec.Name "$($spec.Version) runs, but was not installed for $arch by setup" "Run scripts\setup.bat -Tools $($spec.Name)"
    } else {
        Report PASS $spec.Name "$($spec.Version) ($arch)"
    }
}

$leftovers = @()
if (Test-Path $ToolsDir) {
    $leftovers = @(Get-ChildItem -Force $ToolsDir | Where-Object { $_.Name -like ".staging-*" -or $_.Extension -in ".zip", ".part" })
}
if (Test-Path $DownloadsDir) { $leftovers += @(Get-ChildItem -Force $DownloadsDir) }
if ($leftovers.Count -gt 0) {
    $size = ($leftovers | Where-Object { -not $_.PSIsContainer } | Measure-Object Length -Sum).Sum
    Report WARN "Leftover downloads" "$($leftovers.Count) item(s), $(Format-Size ([long]$size))" "Left by an interrupted setup. Safe to delete once no setup is running: $(($leftovers | ForEach-Object Name) -join ', ')"
}

if (-not $Offline -and $specs.Count -gt 0) {
    Write-Host ""
    Write-Host "Network" -ForegroundColor White
    [Net.ServicePointManager]::SecurityProtocol =
        [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

    foreach ($spec in $specs) {
        $hostName = ([uri]$spec.Url).Host
        try {
            $request = [System.Net.HttpWebRequest]::Create($spec.Url)
            $request.Method = "HEAD"
            $request.UserAgent = "setup-script"
            $request.Timeout = 10000
            $response = $request.GetResponse()
            $length = $response.ContentLength
            $response.Close()
            Report PASS $hostName "$($spec.FileName) reachable ($(Format-Size $length))"
        } catch {
            $status = if ($spec.Required -and -not (Test-Path $spec.Exe)) { "FAIL" } else { "WARN" }
            Report $status $hostName $_.Exception.Message "Check the connection, proxy or firewall. The URL comes from versions.json."
        }
    }
}

Write-Host ""
if ($Fails -gt 0) {
    Write-Host "$Fails problem(s), $Warns warning(s)." -ForegroundColor Red
    exit 1
}
if ($Warns -gt 0) {
    Write-Host "No blocking problem, $Warns warning(s)." -ForegroundColor Yellow
} else {
    Write-Host "Everything looks good." -ForegroundColor Green
}
exit 0
