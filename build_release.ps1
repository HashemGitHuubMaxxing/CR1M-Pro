param(
    [ValidateSet("llvm-mingw", "msvc")]
    [string]$Toolchain = "llvm-mingw",
    [string]$ApiHost = "cr1m.net",
    [ValidateRange(1, 3)]
    [int]$BuildChannel = 1,
    [string]$Compiler = "",
    [string]$OutDir = "",
    [string]$ZipTimestampUtc = "2026-12-25T00:00:00Z",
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

function Import-MsvcDevEnv {
    if ((Get-Command "cl.exe" -ErrorAction SilentlyContinue) -and
        (Get-Command "rc.exe" -ErrorAction SilentlyContinue) -and
        (Get-Command "lib.exe" -ErrorAction SilentlyContinue)) {
        return
    }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw "MSVC toolchain requested, but vswhere.exe was not found."
    }
    $installPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
    if (-not $installPath) {
        throw "Visual Studio C++ x64 build tools were not found via vswhere.exe."
    }
    $vcvars = Join-Path $installPath "VC\Auxiliary\Build\vcvars64.bat"
    if (-not (Test-Path -LiteralPath $vcvars)) {
        throw "vcvars64.bat not found at $vcvars"
    }
    Write-Host "[BUILD] Importing MSVC x64 developer environment..." -ForegroundColor Cyan
    $envLines = cmd.exe /d /c "`"$vcvars`" >nul 2>&1 && set"
    foreach ($line in $envLines) {
        $eq = $line.IndexOf('=')
        if ($eq -gt 0) {
            $k = $line.Substring(0, $eq)
            $v = $line.Substring($eq + 1)
            [System.Environment]::SetEnvironmentVariable($k, $v, "Process")
        }
    }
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
$cargoTarget = Join-Path $root "target\release_$Toolchain"
New-Item -ItemType Directory -Force -Path $objDir | Out-Null

$rootForward = $root.Replace('\', '/')
$cargoHome   = if ($env:CARGO_HOME) { $env:CARGO_HOME } else { Join-Path $env:USERPROFILE ".cargo" }
$rustupHome  = if ($env:RUSTUP_HOME) { $env:RUSTUP_HOME } else { Join-Path $env:USERPROFILE ".rustup" }
$cargoHomeFwd  = $cargoHome.Replace('\', '/')
$rustupHomeFwd = $rustupHome.Replace('\', '/')
$remapFlags = @(
    "--remap-path-prefix=$root=.",
    "--remap-path-prefix=$rootForward=.",
    "--remap-path-prefix=$cargoHome=/cargo",
    "--remap-path-prefix=$cargoHomeFwd=/cargo",
    "--remap-path-prefix=$rustupHome=/rustup",
    "--remap-path-prefix=$rustupHomeFwd=/rustup"
)

$origPath = $env:PATH
$origRustflags = $env:RUSTFLAGS
$origEncoded = $env:CARGO_ENCODED_RUSTFLAGS

try {
    $env:RUSTFLAGS = $null
    $env:CR1M_CORE_LIB_DIR = $objDir
    $env:CR1M_TOOLCHAIN = $Toolchain
    $env:CR1M_API_HOST = $ApiHost
    $env:CR1M_BUILD_CHANNEL = "$BuildChannel"

    if ($Toolchain -eq "llvm-mingw") {
        $cc = Resolve-LlvmMingwClang $Compiler
        $ccDir = Split-Path -Parent $cc
        $clangC = Join-Path $ccDir "x86_64-w64-mingw32-clang.exe"
        if (-not (Test-Path -LiteralPath $clangC)) { $clangC = Join-Path $ccDir "clang.exe" }
        $llvmAr = Join-Path $ccDir "llvm-ar.exe"
        $windres = Join-Path $ccDir "llvm-windres.exe"
        if (-not (Test-Path -LiteralPath $windres)) { $windres = Join-Path $ccDir "windres.exe" }
        if (-not (Test-Path -LiteralPath $llvmAr)) { throw "llvm-ar.exe not found in $ccDir" }
        if (-not (Test-Path -LiteralPath $windres)) { throw "llvm-windres.exe not found in $ccDir" }

        # Put llvm-mingw/bin first on PATH so windows-link raw-dylib locates llvm-dlltool.exe
        $env:PATH = "$ccDir;$origPath"
        $mingwLibDir = Join-Path (Split-Path -Parent $ccDir) "x86_64-w64-mingw32\lib"
        if (-not (Test-Path -LiteralPath $mingwLibDir)) {
            throw "Could not locate x86_64-w64-mingw32\lib under $(Split-Path -Parent $ccDir)"
        }
        $env:CR1M_MINGW_LIB_DIR = $mingwLibDir

        $ccVer = (& $cc --version | Select-Object -First 1)
        $rsVer = (& rustc --version)
        Write-Host "Toolchain : llvm-mingw ($ccVer) + Rust ($rsVer)" -ForegroundColor Green
        Write-Host "API Host  : https://$ApiHost (Channel=$BuildChannel)" -ForegroundColor Green

        # Stage 1A: Compile Windows resources
        $resObj = Join-Path $objDir "cr1m_res.o"
        Invoke-Checked $windres @("--target=pe-x86-64", "-I", $resDir, "-I", (Join-Path $root "include"), $rcPath, "-o", $resObj) "Compile Windows resources (.rc)"
        $env:CR1M_RES_OBJ = $resObj

        # Stage 1B: Compile deterministic C++20 core objects -> libcr1m_core.a
        $objFiles = New-Object System.Collections.Generic.List[string]
        Write-Host "[BUILD] Compiling C++20 core ($($cppFiles.Count) units)..." -ForegroundColor Cyan
        foreach ($src in $cppFiles) {
            $rel = $src.Substring($root.Length + 1).Replace('\', '_').Replace('/', '_')
            $obj = Join-Path $objDir ($rel + ".o")
            $objFiles.Add($obj)
            $cArgs = @(
                "-target", "x86_64-w64-windows-gnu",
                "-std=c++20", "-O2", "-fno-exceptions", "-fno-rtti", "-mguard=cf",
                "-Wall", "-Wextra", "-Wno-unused-parameter",
                "-I", (Join-Path $root "include"),
                "-DCR1M_API_HOST_RAW=$ApiHost",
                "-DCR1M_BUILD_CHANNEL=$BuildChannel",
                "-ffile-prefix-map=$root=.",
                "-ffile-prefix-map=$rootForward=.",
                "-fdebug-prefix-map=$root=.",
                "-fdebug-prefix-map=$rootForward=.",
                "-c", $src, "-o", $obj
            )
            & $cc @cArgs
            if ($LASTEXITCODE -ne 0) {
                throw "C++ compile failed for $src (exit $LASTEXITCODE)"
            }
        }
        $coreLib = Join-Path $objDir "libcr1m_core.a"
        if (Test-Path -LiteralPath $coreLib) { Remove-Item -LiteralPath $coreLib -Force }
        Invoke-Checked $llvmAr (@("rcsD", $coreLib) + $objFiles.ToArray()) "Archive deterministic libcr1m_core.a"

        # Stage 2: Build & link pure Rust Direct2D frontend + C++20 core via gnullvm
        $encFlags = @(
            "--cfg=windows_slim_errors",
            "-C", "linker=$clangC",
            "-C", "link-arg=-Wl,--no-insert-timestamp",
            "-C", "link-arg=-Wl,--build-id=none",
            "-C", "link-arg=-Wl,--dynamicbase",
            "-C", "link-arg=-Wl,--high-entropy-va",
            "-C", "link-arg=-Wl,--nxcompat",
            "-C", "link-arg=-Wl,--tsaware",
            "-C", "link-arg=-Wl,--guard-cf",
            "-C", "link-arg=-Wl,--gc-sections",
            "-C", "link-arg=-Wl,--icf=all"
        ) + $remapFlags
        $env:CARGO_ENCODED_RUSTFLAGS = ($encFlags -join [char]0x1F)

        $cargoArgs = @(
            "build", "--release",
            "--target", "x86_64-pc-windows-gnullvm",
            "--features", "engine-ffi",
            "--bin", "cr1m_pro",
            "--target-dir", $cargoTarget
        )
        if (Test-Path -LiteralPath (Join-Path $root "Cargo.lock")) { $cargoArgs += "--locked" }
        Push-Location $root
        try {
            Invoke-Checked "cargo" $cargoArgs "Build & link Rust UI + C++20 core (x86_64-pc-windows-gnullvm)"
        } finally {
            Pop-Location
        }

        $builtExe = Join-Path $cargoTarget "x86_64-pc-windows-gnullvm\release\cr1m_pro.exe"
        Copy-Item -LiteralPath $builtExe -Destination $outExe -Force
        Set-PeCheckSum $outExe
    } else {
        Import-MsvcDevEnv
        $cl  = if ($Compiler) { $Compiler } else { (Get-Command "cl.exe" -ErrorAction Stop).Source }
        $rc  = (Get-Command "rc.exe" -ErrorAction Stop).Source
        $lib = (Get-Command "lib.exe" -ErrorAction Stop).Source
        $rsVer = (& rustc --version)
        Write-Host "Toolchain : MSVC ($cl) + Rust ($rsVer)" -ForegroundColor Green
        Write-Host "API Host  : https://$ApiHost (Channel=$BuildChannel)" -ForegroundColor Green

        $resFile = Join-Path $objDir "cr1m.res"
        Invoke-Checked $rc @("/nologo", "/i", $resDir, "/i", (Join-Path $root "include"), "/fo", $resFile, $rcPath) "Compile Windows resources (.rc)"
        $env:CR1M_RES_OBJ = $resFile

        $objFiles = New-Object System.Collections.Generic.List[string]
        Write-Host "[BUILD] Compiling C++20 core with MSVC ($($cppFiles.Count) units)..." -ForegroundColor Cyan
        foreach ($src in $cppFiles) {
            $rel = $src.Substring($root.Length + 1).Replace('\', '_').Replace('/', '_')
            $obj = Join-Path $objDir ($rel + ".obj")
            $objFiles.Add($obj)
            $clArgs = @(
                "/nologo", "/c", "/std:c++20", "/O2", "/MT", "/EHsc", "/W3", "/utf-8",
                "/guard:cf", "/Brepro", "/experimental:deterministic",
                "/pathmap:$root=.",
                "/I", (Join-Path $root "include"),
                "/DCR1M_API_HOST_RAW=$ApiHost",
                "/DCR1M_BUILD_CHANNEL=$BuildChannel",
                "/Fo$obj", $src
            )
            & $cl @clArgs
            if ($LASTEXITCODE -ne 0) {
                throw "MSVC compile failed for $src (exit $LASTEXITCODE)"
            }
        }
        $coreLib = Join-Path $objDir "cr1m_core.lib"
        if (Test-Path -LiteralPath $coreLib) { Remove-Item -LiteralPath $coreLib -Force }
        Invoke-Checked $lib (@("/NOLOGO", "/BREPRO", "/OUT:$coreLib") + $objFiles.ToArray()) "Archive deterministic cr1m_core.lib"

        $encFlags = @(
            "--cfg=windows_slim_errors",
            "-C", "target-feature=+crt-static",
            "-C", "control-flow-guard=checks",
            "-C", "link-arg=/BREPRO",
            "-C", "link-arg=/RELEASE",
            "-C", "link-arg=/DEBUG:NONE",
            "-C", "link-arg=/DYNAMICBASE",
            "-C", "link-arg=/HIGHENTROPYVA",
            "-C", "link-arg=/NXCOMPAT",
            "-C", "link-arg=/CETCOMPAT",
            "-C", "link-arg=/GUARD:CF",
            "-C", "link-arg=/OPT:REF",
            "-C", "link-arg=/OPT:ICF"
        ) + $remapFlags
        $env:CARGO_ENCODED_RUSTFLAGS = ($encFlags -join [char]0x1F)

        $cargoArgs = @(
            "build", "--release",
            "--target", "x86_64-pc-windows-msvc",
            "--features", "engine-ffi",
            "--bin", "cr1m_pro",
            "--target-dir", $cargoTarget
        )
        if (Test-Path -LiteralPath (Join-Path $root "Cargo.lock")) { $cargoArgs += "--locked" }
        Push-Location $root
        try {
            Invoke-Checked "cargo" $cargoArgs "Build & link Rust UI + C++20 core (x86_64-pc-windows-msvc)"
        } finally {
            Pop-Location
        }

        $builtExe = Join-Path $cargoTarget "x86_64-pc-windows-msvc\release\cr1m_pro.exe"
        Copy-Item -LiteralPath $builtExe -Destination $outExe -Force
        Set-PeCheckSum $outExe
    }
} finally {
    $env:PATH = $origPath
    $env:RUSTFLAGS = $origRustflags
    $env:CARGO_ENCODED_RUSTFLAGS = $origEncoded
    Remove-Item -Recurse -Force $objDir -ErrorAction SilentlyContinue
}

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
