param(
    [ValidateSet("llvm-mingw", "msvc")]
    [string]$Toolchain = "llvm-mingw",
    [string]$ApiHost = "cr1m.net",
    [ValidateRange(1, 3)]
    [int]$BuildChannel = 1,
    [string]$Compiler = "",
    [string]$OutDir = "",
    [string]$ZipTimestampUtc = "2026-12-16T00:00:00Z",
    [switch]$SkipVerification
)

$ErrorActionPreference = "Stop"
if ($ApiHost -notmatch '^[a-zA-Z0-9.-]+$') {
    throw "Invalid -ApiHost '$ApiHost'. Expected a bare hostname like cr1m.net or staging.cr1m.net."
}

$root = $PSScriptRoot
if (-not $OutDir) {
    $OutDir = Join-Path $root "dist"
} elseif (-not [System.IO.Path]::IsPathRooted($OutDir)) {
    $OutDir = [System.IO.Path]::GetFullPath((Join-Path (Get-Location).Path $OutDir))
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

function Invoke-Checked {
    param([string]$Exe, [string[]]$ArgList, [string]$Label)
    Write-Host "[BUILD] $Label..." -ForegroundColor Cyan
    & $Exe @ArgList
    if ($LASTEXITCODE -ne 0) {
        throw "Step failed ($Label) with exit code $LASTEXITCODE"
    }
}

function Resolve-LlvmMingwClang([string]$explicit) {
    if ($explicit) {
        if (-not (Test-Path -LiteralPath $explicit)) { throw "Compiler not found: $explicit" }
        return $explicit
    }
    $cmd = Get-Command "clang++" -ErrorAction SilentlyContinue
    if ($cmd -and $cmd.Source -notmatch 'Windhawk') { return $cmd.Source }
    $candidates = @(
        "C:\llvm-mingw\bin\clang++.exe",
        "C:\msys64\ucrt64\bin\clang++.exe"
    )
    foreach ($c in $candidates) {
        if (Test-Path -LiteralPath $c) { return $c }
    }
    $wingetRoot = Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages"
    if (Test-Path -LiteralPath $wingetRoot) {
        $found = Get-ChildItem -Path $wingetRoot -Filter "clang++.exe" -Recurse -ErrorAction SilentlyContinue |
                 Where-Object { $_.FullName -match 'llvm-mingw' } | Select-Object -First 1
        if ($found) { return $found.FullName }
    }
    throw "No public LLVM-MinGW clang++ found. Install via: winget install --id MartinStorsjo.LLVM-MinGW.UCRT --exact"
}

function Set-PeCheckSum([string]$exePath) {
    $bytes = [System.IO.File]::ReadAllBytes($exePath)
    $peOff = [BitConverter]::ToInt32($bytes, 0x3C)
    $csumOff = $peOff + 24 + 64
    $bytes[$csumOff]     = 0
    $bytes[$csumOff + 1] = 0
    $bytes[$csumOff + 2] = 0
    $bytes[$csumOff + 3] = 0

    [uint64]$sum = 0
    $len = $bytes.Length
    for ($i = 0; $i -lt ($len - 1); $i += 2) {
        $word = ([uint64]$bytes[$i]) -bor (([uint64]$bytes[$i + 1]) -shl 8)
        $sum += $word
        $sum = ($sum -band 0xFFFF) + ($sum -shr 16)
    }
    if (($len -band 1) -ne 0) {
        $sum += [uint64]$bytes[$len - 1]
        $sum = ($sum -band 0xFFFF) + ($sum -shr 16)
    }
    $sum = ($sum -band 0xFFFF) + ($sum -shr 16)
    [uint32]$finalSum = [uint32](($sum -band 0xFFFF) + [uint64]$len)
    $sumBytes = [BitConverter]::GetBytes($finalSum)
    [Array]::Copy($sumBytes, 0, $bytes, $csumOff, 4)
    [System.IO.File]::WriteAllBytes($exePath, $bytes)
    Write-Host ("[PE] Sealed deterministic PE CheckSum: 0x{0:X8}" -f $finalSum) -ForegroundColor Green
}

function New-DeterministicZip {
    param(
        [string]$ZipPath,
        [array]$Entries,
        [DateTimeOffset]$FixedUtc
    )
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if (Test-Path -LiteralPath $ZipPath) { Remove-Item -LiteralPath $ZipPath -Force }
    $fs = [System.IO.File]::Open($ZipPath, [System.IO.FileMode]::CreateNew, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
    try {
        $archive = New-Object System.IO.Compression.ZipArchive($fs, [System.IO.Compression.ZipArchiveMode]::Create, $false)
        try {
            $sortedEntries = @($Entries)
            [Array]::Sort($sortedEntries, [System.Comparison[object]]{ param($a, $b) [string]::CompareOrdinal($a.Name, $b.Name) })
            foreach ($item in $sortedEntries) {
                $entry = $archive.CreateEntry($item.Name, [System.IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = $FixedUtc
                $entryStream = $entry.Open()
                try {
                    $fileBytes = [System.IO.File]::ReadAllBytes($item.SourcePath)
                    $entryStream.Write($fileBytes, 0, $fileBytes.Length)
                } finally {
                    $entryStream.Dispose()
                }
            }
        } finally {
            $archive.Dispose()
        }
    } finally {
        $fs.Dispose()
    }
}

$cppFiles = Get-ChildItem -Path (Join-Path $root "src") -Filter "*.cpp" -Recurse |
            Sort-Object { $_.FullName.Substring($root.Length + 1).Replace('\', '/') } |
            ForEach-Object { $_.FullName }
if ($cppFiles.Count -eq 0) { throw "No .cpp files found under src/" }

$resDir      = Join-Path $root "resources"
$rcPath      = Join-Path $resDir "cr1m.rc"
$readmePath  = Join-Path $resDir "README.txt"
$configPath  = Join-Path $root "config.txt"
$outExe      = Join-Path $OutDir "CR1M Pro.exe"
$outZip      = Join-Path $OutDir "CR1M Pro.zip"
$outSums     = Join-Path $OutDir "SHA256SUMS.txt"
$objDir      = Join-Path $OutDir "_obj_$Toolchain"
New-Item -ItemType Directory -Force -Path $objDir | Out-Null

$rootForward = $root.Replace('\', '/')

if ($Toolchain -eq "llvm-mingw") {
    $cc = Resolve-LlvmMingwClang $Compiler
    $ccDir = Split-Path -Parent $cc
    $windres = Join-Path $ccDir "llvm-windres.exe"
    if (-not (Test-Path -LiteralPath $windres)) { $windres = Join-Path $ccDir "windres.exe" }
    if (-not (Test-Path -LiteralPath $windres)) {
        $wc = Get-Command "llvm-windres", "windres" -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($wc) { $windres = $wc.Source }
    }
    if (-not $windres -or -not (Test-Path -LiteralPath $windres)) {
        throw "Could not locate llvm-windres or windres alongside $cc."
    }

    $ccVer = (& $cc --version | Select-Object -First 1)
    Write-Host "Toolchain : llvm-mingw ($ccVer)" -ForegroundColor Green
    Write-Host "API Host  : https://$ApiHost (Channel=$BuildChannel)" -ForegroundColor Green

    $resObj = Join-Path $objDir "cr1m_res.o"
    Invoke-Checked $windres @("--target=pe-x86-64", "-I", $resDir, $rcPath, "-o", $resObj) "Compile Windows resources (.rc)"

    $args = @(
        "-target", "x86_64-w64-windows-gnu",
        "-std=c++20", "-O2", "-mguard=cf", "-static", "-s",
        "-Wall", "-Wextra", "-Wno-unused-parameter",
        "-I", (Join-Path $root "include"),
        "-DCR1M_API_HOST_RAW=$ApiHost",
        "-DCR1M_BUILD_CHANNEL=$BuildChannel",
        "-ffile-prefix-map=$root=.",
        "-ffile-prefix-map=$rootForward=.",
        "-fdebug-prefix-map=$root=.",
        "-fdebug-prefix-map=$rootForward=.",
        "-Wl,--no-insert-timestamp",
        "-Wl,--build-id=none",
        "-Wl,--dynamicbase",
        "-Wl,--high-entropy-va",
        "-Wl,--nxcompat",
        "-Wl,--tsaware",
        "-Wl,--guard-cf"
    ) + $cppFiles + @(
        $resObj,
        "-o", $outExe,
        "-lbcrypt", "-ldxgi", "-lwinhttp", "-lwinmm", "-lshell32", "-lole32", "-lpsapi", "-ladvapi32", "-luser32"
    )
    Invoke-Checked $cc $args "Compile CR1M Pro.exe (plain, unencrypted)"
    Set-PeCheckSum $outExe
} else {
    $cl = if ($Compiler) { $Compiler } else { (Get-Command "cl.exe" -ErrorAction Stop).Source }
    $rc = (Get-Command "rc.exe" -ErrorAction Stop).Source
    Write-Host "Toolchain : MSVC ($cl)" -ForegroundColor Green
    Write-Host "API Host  : https://$ApiHost (Channel=$BuildChannel)" -ForegroundColor Green

    $resFile = Join-Path $objDir "cr1m.res"
    Invoke-Checked $rc @("/nologo", "/i", $resDir, "/fo", $resFile, $rcPath) "Compile Windows resources (.rc)"

    $clArgs = @(
        "/nologo", "/std:c++20", "/O2", "/MT", "/EHsc", "/W3", "/utf-8",
        "/guard:cf", "/Brepro", "/experimental:deterministic",
        "/pathmap:$root=.",
        "/I", (Join-Path $root "include"),
        "/DCR1M_API_HOST_RAW=$ApiHost",
        "/DCR1M_BUILD_CHANNEL=$BuildChannel",
        "/Fo$($objDir.Replace('\', '/'))/"
    ) + $cppFiles + @(
        $resFile,
        "/Fe:$outExe",
        "/link", "/NOLOGO", "/RELEASE", "/BREPRO", "/DEBUG:NONE",
        "/DYNAMICBASE", "/HIGHENTROPYVA", "/NXCOMPAT", "/CETCOMPAT", "/GUARD:CF",
        "/OPT:REF", "/OPT:ICF", "/SUBSYSTEM:CONSOLE",
        "bcrypt.lib", "dxgi.lib", "winhttp.lib", "winmm.lib", "shell32.lib",
        "ole32.lib", "psapi.lib", "advapi32.lib", "user32.lib"
    )
    Invoke-Checked $cl $clArgs "Compile CR1M Pro.exe (MSVC plain, unencrypted)"
}

Remove-Item -Recurse -Force $objDir -ErrorAction SilentlyContinue

$fixedUtc = [DateTimeOffset]::Parse($ZipTimestampUtc, [System.Globalization.CultureInfo]::InvariantCulture)
New-DeterministicZip -ZipPath $outZip -FixedUtc $fixedUtc -Entries @(
    @{ Name = "CR1M Pro.exe"; SourcePath = $outExe },
    @{ Name = "README.txt";   SourcePath = $readmePath },
    @{ Name = "config.txt";   SourcePath = $configPath }
)
Write-Host "[PACKAGE] Built deterministic $outZip" -ForegroundColor Cyan

$exeHash = (Get-FileHash -LiteralPath $outExe -Algorithm SHA256).Hash.ToLowerInvariant()
$zipHash = (Get-FileHash -LiteralPath $outZip -Algorithm SHA256).Hash.ToLowerInvariant()
$exeBytes = (Get-Item -LiteralPath $outExe).Length
$zipBytes = (Get-Item -LiteralPath $outZip).Length

$sumsContent = "$exeHash  CR1M Pro.exe`n$zipHash  CR1M Pro.zip`n"
[System.IO.File]::WriteAllText($outSums, $sumsContent, (New-Object System.Text.UTF8Encoding($false)))

if (-not $SkipVerification) {
    $verifyArgs = @{
        ExePath         = $outExe
        ZipPath         = $outZip
        ExpectedApiHost = $ApiHost
    }
    if ($Toolchain -eq "msvc") { $verifyArgs["AllowMsvcCrt"] = $true }
    & (Join-Path $root "scripts\verify_plain_pe.ps1") @verifyArgs
    if ($LASTEXITCODE -ne 0) {
        throw "Plain PE verification failed!"
    }
}

Write-Host ""
Write-Host "=== PLAIN RELEASE BUILD COMPLETE ($Toolchain) ===" -ForegroundColor Green
Write-Host ("CR1M Pro.exe : {0} bytes | SHA-256: {1}" -f $exeBytes, $exeHash)
Write-Host ("CR1M Pro.zip : {0} bytes | SHA-256: {1}" -f $zipBytes, $zipHash)
