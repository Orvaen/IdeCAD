# Installs the portable toolchain described in versions.json into tools\.
#
#   setup.ps1                    install required tools (Zig)
#   setup.ps1 -Tools go,python   install the named tools
#   setup.ps1 -All               install every tool in versions.json
#   setup.ps1 -Force             reinstall even if already up to date
#   setup.ps1 -Arch arm64        override architecture detection

[CmdletBinding()]
param(
    [string[]]$Tools,
    [switch]$All,
    [switch]$Force,
    [ValidateSet("x64", "arm64")]
    [string]$Arch
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common.ps1")

[Net.ServicePointManager]::SecurityProtocol =
    [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

function Show-Progress([string]$Label, [long]$Done, [long]$Total, [double]$Speed, [switch]$Final) {
    $speedText = "{0}/s" -f (Format-Size ([long]$Speed))
    if ($Total -gt 0) {
        $pct = [int][math]::Floor(100 * $Done / $Total)
        $width = 30
        $filled = [int][math]::Floor($width * $Done / $Total)
        $bar = ("#" * $filled) + ("." * ($width - $filled))
        $line = "  [{0}] {1,3}%  {2} / {3}  {4}" -f $bar, $pct, (Format-Size $Done), (Format-Size $Total), $speedText
    } else {
        $line = "  {0} downloaded  {1}" -f (Format-Size $Done), $speedText
    }

    if ([Console]::IsOutputRedirected) {
        # No carriage-return tricks in a log file: one line per 10%.
        $step = if ($Total -gt 0) { [int][math]::Floor(10 * $Done / $Total) } else { -1 }
        if ($Final -or $step -gt $script:LastStep) { Write-Host $line }
        $script:LastStep = $step
    } else {
        [Console]::Write("`r" + $line.PadRight(78))
        if ($Final) { [Console]::WriteLine() }
    }
}

function Get-FileWithProgress([string]$Url, [string]$Destination) {
    $request = [System.Net.HttpWebRequest]::Create($Url)
    $request.UserAgent = "setup-script"
    $request.Timeout = 30000
    $request.ReadWriteTimeout = 60000

    $response = $request.GetResponse()
    try {
        $total = $response.ContentLength
        $in = $response.GetResponseStream()
        $out = [System.IO.File]::Create($Destination)
        try {
            $buffer = New-Object byte[] (256KB)
            $done = [long]0
            $script:LastStep = -1
            $clock = [System.Diagnostics.Stopwatch]::StartNew()
            $lastDraw = [long]-1000
            while (($read = $in.Read($buffer, 0, $buffer.Length)) -gt 0) {
                $out.Write($buffer, 0, $read)
                $done += $read
                if ($clock.ElapsedMilliseconds - $lastDraw -ge 150) {
                    $lastDraw = $clock.ElapsedMilliseconds
                    Show-Progress $Url $done $total ($done / [math]::Max($clock.Elapsed.TotalSeconds, 0.001))
                }
            }
            Show-Progress $Url $done $total ($done / [math]::Max($clock.Elapsed.TotalSeconds, 0.001)) -Final
            if ($total -gt 0 -and $done -ne $total) {
                throw "Connection closed early ($done of $total bytes)."
            }
        } finally {
            $out.Dispose()
            $in.Dispose()
        }
    } finally {
        $response.Close()
    }
}

function Test-Sha256([string]$Path, [string]$Expected) {
    return ((Get-FileHash -Path $Path -Algorithm SHA256).Hash.ToLowerInvariant() -eq $Expected)
}

function Get-VerifiedArchive($Spec) {
    New-Item -ItemType Directory -Force $DownloadsDir | Out-Null
    $archive = Join-Path $DownloadsDir $Spec.FileName
    $partial = "$archive.part"

    if ((Test-Path $archive) -and (Test-Sha256 $archive $Spec.Sha256)) {
        Write-Info "Using verified archive already on disk: $($Spec.FileName)"
        return $archive
    }

    $attempts = 3
    for ($i = 1; $i -le $attempts; $i++) {
        Write-Info "Downloading $($Spec.Url)"
        try {
            Get-FileWithProgress $Spec.Url $partial
            break
        } catch {
            if (-not [Console]::IsOutputRedirected) { [Console]::WriteLine() }
            if ($i -eq $attempts) { throw "Download failed after $attempts attempts: $($_.Exception.Message)" }
            Write-Warn "Download failed ($($_.Exception.Message)). Retrying ($($i + 1)/$attempts)..."
            Start-Sleep -Seconds 2
        }
    }

    Write-Info "Verifying SHA-256..."
    $actual = (Get-FileHash -Path $partial -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $Spec.Sha256) {
        Remove-Item $partial -Force
        throw ("SHA-256 mismatch for $($Spec.FileName).`n" +
               "  expected: $($Spec.Sha256)`n" +
               "  actual:   $actual`n" +
               "The file was deleted. Nothing was installed.")
    }
    Write-Ok "SHA-256 verified"

    Move-Item -Path $partial -Destination $archive -Force
    return $archive
}

function Invoke-WithRetry([scriptblock]$Action) {
    # Antivirus scanners briefly lock freshly extracted files.
    for ($i = 1; ; $i++) {
        try { & $Action; return } catch {
            if ($i -ge 5) { throw }
            Start-Sleep -Milliseconds 800
        }
    }
}

function Install-Tool($Spec) {
    $label = "$($Spec.Name) $($Spec.Version) ($($Spec.Arch))"

    if (-not $Force) {
        if (Test-ToolInstalled $Spec) {
            Write-Ok "$label already installed"
            return
        }
        # Installed by an older setup script (no marker): adopt it if the version matches.
        if ((Test-Path $Spec.Exe) -and -not (Test-Path $Spec.Marker)) {
            $reported = ""
            try { $reported = (& $Spec.Exe @($Spec.VersionArgs) 2>&1 | Out-String) } catch {}
            if ($reported -match [regex]::Escape($Spec.Version) + '(?![\d.])') {
                Set-Content -Path $Spec.Marker -Value $Spec.MarkerValue -Encoding ascii
                Write-Ok "$label already installed"
                return
            }
        }
    }

    Write-Info "Installing $label"
    $archive = Get-VerifiedArchive $Spec

    $staging = Join-Path $ToolsDir ".staging-$($Spec.Name)"
    if (Test-Path $staging) { Remove-Item $staging -Recurse -Force }

    Write-Info "Extracting $($Spec.FileName)..."
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::ExtractToDirectory($archive, $staging)

    # Archives either wrap everything in a single top-level folder (Zig, Go)
    # or put the files at the root (Python embeddable).
    $entries = @(Get-ChildItem -Force $staging)
    $source = $staging
    if ($entries.Count -eq 1 -and $entries[0].PSIsContainer) { $source = $entries[0].FullName }

    if (Test-Path $Spec.Dir) {
        Invoke-WithRetry { Remove-Item $Spec.Dir -Recurse -Force }
    }
    Invoke-WithRetry { Move-Item -Path $source -Destination $Spec.Dir }
    if (Test-Path $staging) { Remove-Item $staging -Recurse -Force }

    if (-not (Test-Path $Spec.Exe)) {
        throw "Extraction finished but $($Spec.Exe) is missing."
    }

    Set-Content -Path $Spec.Marker -Value $Spec.MarkerValue -Encoding ascii
    Remove-Item $archive -Force
    Write-Ok "$label installed in $($Spec.Dir)"
}

try {
    if (-not $Arch) { $Arch = Get-HostArch }
    Write-Info "Architecture: $Arch"

    $specs = @(Get-ToolSpecs $Arch)

    if ($All) {
        $selected = $specs
    } elseif ($Tools) {
        # Accept both "-Tools go,python" and "-Tools go python" (the .bat forwards raw text).
        $names = @($Tools | ForEach-Object { $_ -split ',' } | Where-Object { $_ } | ForEach-Object { $_.Trim().ToLowerInvariant() })
        $unknown = @($names | Where-Object { $specs.Name -notcontains $_ })
        if ($unknown) { throw "Unknown tool(s): $($unknown -join ', '). Available: $($specs.Name -join ', ')" }
        $selected = @($specs | Where-Object { $names -contains $_.Name })
    } else {
        $selected = @($specs | Where-Object { $_.Required })
    }

    New-Item -ItemType Directory -Force $ToolsDir | Out-Null
    foreach ($spec in $selected) { Install-Tool $spec }
    exit 0
} catch {
    Write-Err $_.Exception.Message
    exit 1
}
