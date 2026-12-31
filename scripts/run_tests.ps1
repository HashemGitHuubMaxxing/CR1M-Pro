param(
    [switch]$CppOnly,
    [switch]$RustOnly
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

function Resolve-LlvmMingwClang {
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
    throw "No public LLVM-MinGW clang++ found."
}

if (-not $RustOnly) {
    $cc = Resolve-LlvmMingwClang
    Write-Host "[TEST] Compiling C++20 core unit tests with $cc..." -ForegroundColor Cyan
    $cppFiles = Get-ChildItem -Path (Join-Path $root "src") -Filter "*.cpp" -Recurse |
                Sort-Object FullName | ForEach-Object { $_.FullName }
    $testDir = Join-Path $root "target\cpp_tests"
    New-Item -ItemType Directory -Force -Path $testDir | Out-Null
    $testExe = Join-Path $testDir "test_cpp_core.exe"

    $args = @(
        "-target", "x86_64-w64-windows-gnu",
        "-std=c++20", "-O2", "-fno-exceptions", "-fno-rtti",
        "-Wall", "-Wextra", "-Wno-unused-parameter",
        "-I", (Join-Path $root "include"),
        "-DCR1M_API_HOST_RAW=cr1m.net",
        "-DCR1M_BUILD_CHANNEL=1",
        (Join-Path $root "tests\test_cpp_core.cpp")
    ) + $cppFiles + @(
        "-o", $testExe,
        "-lbcrypt", "-lcrypt32", "-ldxgi", "-liphlpapi", "-lwinhttp", "-lwinmm", "-lshell32", "-lole32", "-lpsapi", "-ladvapi32", "-luser32", "-luuid"
    )

    & $cc @args
    if ($LASTEXITCODE -ne 0) {
        throw "C++20 unit test build failed with exit code $LASTEXITCODE"
    }

    Write-Host "[TEST] Running test_cpp_core.exe..." -ForegroundColor Cyan
    & $testExe
    if ($LASTEXITCODE -ne 0) {
        throw "C++20 unit tests failed with exit code $LASTEXITCODE"
    }
}

if (-not $CppOnly) {
    Write-Host "[TEST] Running Rust UI unit tests (cargo test --lib)..." -ForegroundColor Cyan
    Push-Location $root
    try {
        & cargo test --lib
        if ($LASTEXITCODE -ne 0) {
            throw "Rust UI unit tests failed with exit code $LASTEXITCODE"
        }
    } finally {
        Pop-Location
    }
}

Write-Host "[PASS] All requested tests passed!" -ForegroundColor Green
