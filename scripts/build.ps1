# Incremental, parallel build of src\ with the portable Zig toolchain.
#
#   build.ps1                 Release build (default)
#   build.ps1 Debug           Debug build
#   build.ps1 Release -Jobs 6 parallel compiler processes (default: half the cores)
#   build.ps1 -Rebuild        discard objects of this configuration, then build
#   build.ps1 -Clean          delete objects and binaries of this configuration
#   build.ps1 -Target arm64   cross-compile (default: host architecture)
#   build.ps1 -Run            build, then launch the application
#
# Output:  bin\<Config>\app.exe (bin\<Config>-<target>\ when cross-compiling)
# Objects: .cache\obj\<Config>-<target>\

[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [ValidateRange(1, 256)]
    # Half of the cores by default: using all of them pins the CPU at 100% and
    # sends the fans to full speed. "-Jobs N" (or IDECAD_JOBS=N) overrides it.
    [int]$Jobs = $(if ($env:IDECAD_JOBS -match '^\d+$' -and [int]$env:IDECAD_JOBS -ge 1) { [int]$env:IDECAD_JOBS }
                   else { [math]::Max(1, [math]::Ceiling([Environment]::ProcessorCount / 2)) }),
    [ValidateSet("x64", "arm64")]
    [string]$Target,
    [switch]$Rebuild,
    [switch]$Clean,
    [switch]$Run
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common.ps1")

$AppName    = "app.exe"
$SourceDir  = "src"
$Extensions = @(".cpp", ".cc", ".cxx", ".c", ".rc")
$Libraries  = @("-luser32", "-lgdi32", "-ldwmapi", "-ld3d11", "-ldxgi", "-ld3dcompiler_47", "-ld2d1", "-ldwrite", "-lcomdlg32", "-lshell32", "-lole32", "-lwinhttp", "-lcrypt32", "-lws2_32", "-lbcrypt", "-lwindowscodecs", "-luuid")

function Join-ProcessArgs([string[]]$List) {
    ($List | ForEach-Object {
        if ($_ -match '[\s"]') {
            '"' + (($_ -replace '(\\*)"', '$1$1\"') -replace '(\\+)$', '$1$1') + '"'
        } else { $_ }
    }) -join ' '
}

function Start-Tool([string]$Exe, [string[]]$ArgList) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $Exe
    $psi.Arguments = Join-ProcessArgs $ArgList
    $psi.WorkingDirectory = $Root
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    # Below normal priority: the rest of the machine stays responsive during a build.
    # (Fails harmlessly when the process has already exited.)
    try { $p.PriorityClass = [System.Diagnostics.ProcessPriorityClass]::BelowNormal } catch {}
    [pscustomobject]@{
        Process = $p
        StdOut  = $p.StandardOutput.ReadToEndAsync()
        StdErr  = $p.StandardError.ReadToEndAsync()
    }
}

function Complete-Tool($Run) {
    $Run.Process.WaitForExit()
    $text = ($Run.StdOut.Result + $Run.StdErr.Result).TrimEnd()
    if ($text) { Write-Host $text }
    $code = $Run.Process.ExitCode
    $Run.Process.Dispose()
    return $code
}

# Returns the prerequisite paths listed in a dependency file. Two formats:
# a JSON array (resource compiler), or a Makefile rule written by "-MD -MF"
# (C/C++), where spaces inside paths are escaped as "\ ".
function Get-DepFileEntries([string]$Path) {
    $text = [System.IO.File]::ReadAllText($Path)
    if ($text.TrimStart().StartsWith("[")) { return @($text | ConvertFrom-Json) }
    $text = $text -replace '\\\r?\n', ' '
    $colon = $text.IndexOf(": ")
    if ($colon -lt 0) { return @() }
    $rest = $text.Substring($colon + 2)
    foreach ($m in [regex]::Matches($rest, '(?:\\ |\S)+')) {
        $m.Value.Replace('\ ', ' ').Replace('\#', '#').Replace('$$', '$')
    }
}

function Test-ObjectUpToDate($Unit) {
    if (-not (Test-Path -LiteralPath $Unit.ObjFull)) { return $false }
    if (-not (Test-Path -LiteralPath $Unit.DepFull)) { return $false }
    $objTime = [System.IO.File]::GetLastWriteTimeUtc($Unit.ObjFull)
    foreach ($dep in (Get-DepFileEntries $Unit.DepFull)) {
        $full = if ([System.IO.Path]::IsPathRooted($dep)) { $dep } else { Join-Path $Root $dep }
        if (-not [System.IO.File]::Exists($full)) { return $false }
        if ([System.IO.File]::GetLastWriteTimeUtc($full) -gt $objTime) { return $false }
    }
    return $true
}

try {
    $Config = (Get-Culture).TextInfo.ToTitleCase($Config.ToLowerInvariant())
    if (-not $Target) { $Target = Get-HostArch }
    $triple = if ($Target -eq "arm64") { "aarch64-windows-gnu" } else { "x86_64-windows-gnu" }

    $objRel = ".cache/obj/$Config-$Target"
    $objDir = Join-Path $Root ($objRel -replace '/', '\')
    # Cross-compiled binaries get their own folder so they never overwrite native ones.
    $binName = if ($Target -eq (Get-HostArch)) { $Config } else { "$Config-$Target" }
    $binDir  = Join-Path $Root "bin\$binName"
    $exe     = Join-Path $binDir $AppName

    if ($Clean -or $Rebuild) {
        if (Test-Path $objDir) { Remove-Item $objDir -Recurse -Force }
        if ($Clean) {
            if (Test-Path $binDir) { Remove-Item $binDir -Recurse -Force }
            Write-Ok "Cleaned $Config ($Target)"
            exit 0
        }
    }

    # --- Toolchain -----------------------------------------------------------
    $zigSpec = Get-ToolSpecs (Get-HostArch) | Where-Object { $_.Name -eq "zig" }
    if (-not (Test-ToolInstalled $zigSpec)) {
        & (Join-Path $PSScriptRoot "setup.ps1")
        if ($LASTEXITCODE -ne 0) { throw "Toolchain setup failed." }
    }
    $zig = $zigSpec.Exe
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $CacheDir "zig\global"
    $env:ZIG_LOCAL_CACHE_DIR  = Join-Path $CacheDir "zig\local"

    # --- Flags ---------------------------------------------------------------
    # "-I src": headers are included by their path from src\, e.g. "core/config.h".
    $common = @("-target", $triple, "-I", $SourceDir, "-DUNICODE", "-D_UNICODE")
    if ($Config -eq "Debug") {
        $common += @("-O0", "-g", "-D_DEBUG")
    } else {
        $common += @("-O2", "-DNDEBUG")
    }
    $cxxFlags  = $common + @("-std=c++20")
    $cFlags    = $common + @("-std=c17")
    # GUI subsystem: no console window opens with the application.
    # (zig silently ignores the usual "-mwindows".)
    $linkFlags = $common + @("-Wl,--subsystem,windows") + $Libraries

    # --- Sources -------------------------------------------------------------
    $srcFull = Join-Path $Root $SourceDir
    if (-not (Test-Path $srcFull)) { throw "Source folder not found: $srcFull" }
    $files = @(Get-ChildItem -Path $srcFull -Recurse -File |
        Where-Object { $Extensions -contains $_.Extension.ToLowerInvariant() } |
        Sort-Object FullName)
    if ($files.Count -eq 0) { throw "No source files ($($Extensions -join ', ')) found in $srcFull" }

    $units = foreach ($f in $files) {
        $rel = $f.FullName.Substring($Root.Length + 1) -replace '\\', '/'
        [pscustomobject]@{
            Rel     = $rel
            IsC     = ($f.Extension -ieq ".c")
            IsRc    = ($f.Extension -ieq ".rc")
            Obj     = "$objRel/$rel.o"
            ObjFull = Join-Path $objDir (($rel + ".o") -replace '/', '\')
            DepFull = Join-Path $objDir (($rel + ".d") -replace '/', '\')
        }
    }
    $units = @($units)

    # A change of compiler version or flags invalidates every object.
    $signature = (@("zig $($zigSpec.Version)", "c++: $cxxFlags", "c: $cFlags") -join "`n")
    $signatureFile = Join-Path $objDir ".flags"
    if ((Test-Path $objDir) -and
        (-not (Test-Path $signatureFile) -or ((Get-Content -Raw $signatureFile).Trim() -ne $signature))) {
        Write-Info "Compiler or flags changed: rebuilding everything"
        Remove-Item $objDir -Recurse -Force
    }
    New-Item -ItemType Directory -Force $objDir | Out-Null
    Set-Content -Path $signatureFile -Value $signature -Encoding ascii

    # --- Compile (incremental, parallel) -------------------------------------
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    $stale = @($units | Where-Object { -not (Test-ObjectUpToDate $_) })
    $fresh = $units.Count - $stale.Count

    Write-Host "[BUILD] $Config ($triple): $($stale.Count) to compile, $fresh up to date, $([math]::Min($Jobs, [math]::Max($stale.Count, 1))) job(s)"

    $queue = New-Object System.Collections.Queue
    $stale | ForEach-Object { $queue.Enqueue($_) }
    $running = New-Object System.Collections.ArrayList
    $failed = 0
    $started = 0

    while ($queue.Count -gt 0 -or $running.Count -gt 0) {
        while ($failed -eq 0 -and $queue.Count -gt 0 -and $running.Count -lt $Jobs) {
            $u = $queue.Dequeue()
            $started++
            New-Item -ItemType Directory -Force (Split-Path -Parent $u.ObjFull) | Out-Null
            $depRel = $u.Obj -replace '\.o$', '.d'
            if ($u.IsRc) {
                Write-Host ("[RC] ({0}/{1}) {2}" -f $started, $stale.Count, $u.Rel)
                $argList = @("rc", "/:output-format", "coff", "/:target", $triple, "/:depfile", $depRel, "/fo", $u.Obj, "--", $u.Rel)
            } else {
                Write-Host ("[CC] ({0}/{1}) {2}" -f $started, $stale.Count, $u.Rel)
                if ($u.IsC) { $driver = "cc"; $flags = $cFlags } else { $driver = "c++"; $flags = $cxxFlags }
                $argList = @($driver, "-c", $u.Rel) + $flags + @("-MD", "-MF", $depRel, "-o", $u.Obj)
            }
            $proc = Start-Tool $zig $argList
            [void]$running.Add([pscustomobject]@{ Unit = $u; Run = $proc })
        }
        if ($failed -gt 0) { $queue.Clear() }

        $done = @($running | Where-Object { $_.Run.Process.HasExited })
        if ($done.Count -eq 0) { Start-Sleep -Milliseconds 15; continue }
        foreach ($d in $done) {
            $running.Remove($d)
            if ((Complete-Tool $d.Run) -ne 0) {
                $failed++
                Write-Err "Compilation failed: $($d.Unit.Rel)"
                if (Test-Path -LiteralPath $d.Unit.ObjFull) { Remove-Item -LiteralPath $d.Unit.ObjFull -Force }
            }
        }
    }
    if ($failed -gt 0) { throw "Build failed ($failed file(s) with errors)." }

    # --- Link ----------------------------------------------------------------
    $objList = @($units | ForEach-Object { $_.Obj })
    $linkSignature = ($linkFlags + $objList) -join "`n"
    $linkSignatureFile = Join-Path $objDir ".link"

    $needLink = ($stale.Count -gt 0) -or -not (Test-Path $exe) -or
                -not (Test-Path $linkSignatureFile) -or
                ((Get-Content -Raw $linkSignatureFile).TrimEnd() -ne $linkSignature)
    if (-not $needLink) {
        $exeTime = [System.IO.File]::GetLastWriteTimeUtc($exe)
        $needLink = [bool]($units | Where-Object { [System.IO.File]::GetLastWriteTimeUtc($_.ObjFull) -gt $exeTime })
    }

    if ($needLink) {
        New-Item -ItemType Directory -Force $binDir | Out-Null
        Write-Host "[LINK] bin/$binName/$AppName"
        $proc = Start-Tool $zig (@("c++") + $objList + $linkFlags + @("-o", "bin/$binName/$AppName"))
        if ((Complete-Tool $proc) -ne 0) { throw "Link failed." }
        Set-Content -Path $linkSignatureFile -Value $linkSignature -Encoding ascii
    }

    $elapsed = "{0:N1}s" -f $clock.Elapsed.TotalSeconds
    if ($stale.Count -eq 0 -and -not $needLink) {
        Write-Ok "Nothing to do: bin\$binName\$AppName is up to date ($elapsed)"
    } else {
        Write-Ok "Build successful: bin\$binName\$AppName ($elapsed)"
    }

    if ($Run) {
        if ($Target -ne (Get-HostArch)) { throw "Cannot run a $Target binary on this machine." }
        Write-Info "Launching bin\$binName\$AppName"
        Start-Process -FilePath $exe -WorkingDirectory $Root
    }
    exit 0
} catch {
    Write-Err $_.Exception.Message
    exit 1
}
