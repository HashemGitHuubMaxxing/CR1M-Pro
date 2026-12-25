param(
    [Parameter(Mandatory = $true)]
    [string]$ExePath,
    [string]$ZipPath = "",
    [string]$ExpectedApiHost = "cr1m.net",
    [string]$ExpectedVersion = "2.7.0.0",
    [switch]$AllowMsvcCrt
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $ExePath)) { throw "Executable not found: $ExePath" }

Add-Type -AssemblyName System.Drawing
$ic = [System.Drawing.Icon]::ExtractAssociatedIcon($ExePath)
if (-not $ic) { throw "Embedded application icon missing from $ExePath" }
Write-Output ("Icon            : " + $ic.Width + "x" + $ic.Height)
$ic.Dispose()

$vi = (Get-Item -LiteralPath $ExePath).VersionInfo
Write-Output ("VersionInfo     : Company='{0}' Product='{1}' FileVer='{2}' ProdVer='{3}' Orig='{4}' Copyright='{5}'" -f `
    $vi.CompanyName, $vi.ProductName, $vi.FileVersion, $vi.ProductVersion, $vi.OriginalFilename, $vi.LegalCopyright)

$failures = New-Object System.Collections.Generic.List[string]
if ($vi.CompanyName -ne "CR1M")               { $failures.Add("CompanyName mismatch: '$($vi.CompanyName)'") }
if ($vi.ProductName -ne "CR1M Pro Mod")       { $failures.Add("ProductName mismatch: '$($vi.ProductName)'") }
if ($vi.OriginalFilename -ne "CR1M Pro.exe")  { $failures.Add("OriginalFilename mismatch: '$($vi.OriginalFilename)'") }
if ([string]::IsNullOrWhiteSpace($vi.LegalCopyright)) { $failures.Add("LegalCopyright is empty") }
if ($vi.FileVersion -ne $ExpectedVersion)     { $failures.Add("FileVersion mismatch: expected '$ExpectedVersion', got '$($vi.FileVersion)'") }
if ($vi.ProductVersion -ne $ExpectedVersion)  { $failures.Add("ProductVersion mismatch: expected '$ExpectedVersion', got '$($vi.ProductVersion)'") }

$b = [System.IO.File]::ReadAllBytes($ExePath)
$peOff = [BitConverter]::ToInt32($b, 0x3C)
$magic = [BitConverter]::ToUInt16($b, $peOff + 24)
if ($magic -ne 0x020B) { throw ("Expected x64 PE32+ (0x020B), got 0x" + $magic.ToString("X4")) }

$numSec    = [BitConverter]::ToUInt16($b, $peOff + 6)
$optSz     = [BitConverter]::ToUInt16($b, $peOff + 20)
$secOff    = $peOff + 24 + $optSz
$csum      = [BitConverter]::ToUInt32($b, $peOff + 24 + 64)
$subsystem = [BitConverter]::ToUInt16($b, $peOff + 24 + 68)
$dllChar   = [BitConverter]::ToUInt16($b, $peOff + 24 + 70)

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class PeAuditNative {
    [DllImport("imagehlp.dll", SetLastError = true)]
    public static extern IntPtr CheckSumMappedFile(byte[] BaseAddress, uint FileLength, out uint HeaderSum, out uint CheckSum);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr LoadLibraryExW(string lpLibFileName, IntPtr hFile, uint dwFlags);

    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern bool FreeLibrary(IntPtr hModule);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr FindResourceW(IntPtr hModule, IntPtr lpName, IntPtr lpType);
}
"@ -ErrorAction SilentlyContinue

[uint32]$hdrSum = 0
[uint32]$calcSum = 0
[void][PeAuditNative]::CheckSumMappedFile($b, [uint32]$b.Length, [ref]$hdrSum, [ref]$calcSum)
Write-Output ("PE x64          : Size={0} NumSec={1} Subsys={2} CheckSum=0x{3:X8} (Expected=0x{4:X8}) DllChar=0x{5:X4}" -f `
    $b.Length, $numSec, $subsystem, $csum, $calcSum, $dllChar)

if ($csum -eq 0 -or $csum -ne $calcSum) {
    $failures.Add(("Invalid PE CheckSum: header=0x{0:X8}, expected=0x{1:X8}" -f $csum, $calcSum))
}
if ($subsystem -ne 2) {
    $failures.Add("Expected IMAGE_SUBSYSTEM_WINDOWS_GUI (2), got $subsystem")
}
if (($dllChar -band 0x0040) -eq 0) { $failures.Add("Missing DYNAMIC_BASE (ASLR) in DllCharacteristics") }
if (($dllChar -band 0x0020) -eq 0) { $failures.Add("Missing HIGH_ENTROPY_VA in DllCharacteristics") }
if (($dllChar -band 0x0100) -eq 0) { $failures.Add("Missing NX_COMPAT (DEP) in DllCharacteristics") }
if (($dllChar -band 0x4000) -eq 0) { $failures.Add("Missing GUARD_CF (Control Flow Guard) in DllCharacteristics") }

# Verify embedded UI resources (5 group icons: 1..5 and 4 RCDATA PNGs: 101..104)
$hMod = [PeAuditNative]::LoadLibraryExW($ExePath, [IntPtr]::Zero, 0x00000002) # LOAD_LIBRARY_AS_DATAFILE
if ($hMod -eq [IntPtr]::Zero) {
    $failures.Add("Failed to load PE as datafile to verify resources")
} else {
    try {
        foreach ($iconId in @(1, 2, 3, 4, 5)) {
            $r = [PeAuditNative]::FindResourceW($hMod, [IntPtr]$iconId, [IntPtr]14) # RT_GROUP_ICON = 14
            if ($r -eq [IntPtr]::Zero) { $failures.Add("Missing embedded RT_GROUP_ICON resource ID $iconId") }
        }
        foreach ($pngId in @(101, 102, 103, 104)) {
            $r = [PeAuditNative]::FindResourceW($hMod, [IntPtr]$pngId, [IntPtr]10) # RT_RCDATA = 10
            if ($r -eq [IntPtr]::Zero) { $failures.Add("Missing embedded RCDATA PNG resource ID $pngId") }
        }
        Write-Output "Resources       : Verified 5 ICONs (1..5) + 4 RCDATA PNGs (101..104)"
    } finally {
        [void][PeAuditNative]::FreeLibrary($hMod)
    }
}

function Get-Entropy([byte[]]$arr, [int]$off, [int]$len) {
    if ($len -le 0) { return 0.0 }
    $cnt = New-Object int[] 256
    $end = [Math]::Min($arr.Length, $off + $len)
    $n = $end - $off
    for ($i = $off; $i -lt $end; $i++) { $cnt[$arr[$i]]++ }
    $e = 0.0
    for ($i = 0; $i -lt 256; $i++) {
        if ($cnt[$i] -gt 0) {
            $p = $cnt[$i] / [double]$n
            $e -= $p * [Math]::Log($p, 2.0)
        }
    }
    return $e
}

function RvaToOff([byte[]]$b, [int]$secOff, [int]$numSec, [uint32]$rva) {
    for ($i = 0; $i -lt $numSec; $i++) {
        $s = $secOff + $i * 40
        $va = [BitConverter]::ToUInt32($b, $s + 12)
        $vs = [BitConverter]::ToUInt32($b, $s + 8)
        $rs = [BitConverter]::ToUInt32($b, $s + 16)
        $rp = [BitConverter]::ToUInt32($b, $s + 20)
        $maxSz = [Math]::Max($vs, $rs)
        if ($rva -ge $va -and $rva -lt ($va + $maxSz)) {
            $off = [int]($rp + ($rva - $va))
            if ($off -lt $b.Length) { return $off }
        }
    }
    return -1
}

function ReadCString([byte[]]$b, [int]$off) {
    if ($off -lt 0 -or $off -ge $b.Length) { return "" }
    $end = $off
    while ($end -lt $b.Length -and $b[$end] -ne 0) { $end++ }
    return [System.Text.Encoding]::ASCII.GetString($b, $off, $end - $off)
}

Write-Output "--- SECTIONS ---"
for ($i = 0; $i -lt $numSec; $i++) {
    $s = $secOff + $i * 40
    $name = [System.Text.Encoding]::ASCII.GetString($b, $s, 8).TrimEnd([char]0)
    $vs = [BitConverter]::ToUInt32($b, $s + 8)
    $va = [BitConverter]::ToUInt32($b, $s + 12)
    $rs = [BitConverter]::ToUInt32($b, $s + 16)
    $rp = [BitConverter]::ToUInt32($b, $s + 20)
    $ch = [BitConverter]::ToUInt32($b, $s + 36)
    $ent = Get-Entropy $b ([int]$rp) ([int][Math]::Min($vs, $rs))
    Write-Output ("  {0,-8} VA=0x{1:X6} VS=0x{2:X6} Raw=0x{3:X6} Char=0x{4:X8} Ent={5:F3}" -f $name, $va, $vs, $rs, $ch, $ent)

    if ($name -in @(".cr1ma", ".cr1me", "UPX0", "UPX1")) {
        $failures.Add("Forbidden packed/encrypted section present: $name")
    }
    if ($name -ne ".rsrc" -and $ent -gt 6.8) {
        $failures.Add(("High entropy section {0} ({1:F3} > 6.8) looks packed/encrypted" -f $name, $ent))
    }
}

Write-Output "--- STATIC IAT & DLL AUDIT ---"
$impRva = [BitConverter]::ToUInt32($b, $peOff + 24 + 112 + 1 * 8)
$impOff = RvaToOff $b $secOff $numSec $impRva
$forbiddenApis = if ($AllowMsvcCrt) {
    @("CheckRemoteDebuggerPresent", "NtQueryInformationProcess", "OutputDebugString")
} else {
    @("IsDebuggerPresent", "CheckRemoteDebuggerPresent", "NtQueryInformationProcess", "OutputDebugString")
}
$forbiddenDllSubstrings = @("libstdc++", "libgcc", "libwinpthread", "vcruntime", "msvcp", "libc++", "libunwind")
$importedDlls = New-Object System.Collections.Generic.List[string]
while ($impOff -gt 0 -and ($impOff + 20) -le $b.Length) {
    $oft = [BitConverter]::ToUInt32($b, $impOff)
    $nameRva = [BitConverter]::ToUInt32($b, $impOff + 12)
    $ft = [BitConverter]::ToUInt32($b, $impOff + 16)
    if ($nameRva -eq 0) { break }
    $dll = ReadCString $b (RvaToOff $b $secOff $numSec $nameRva)
    $importedDlls.Add($dll)
    $dllLower = $dll.ToLowerInvariant()
    foreach ($badDll in $forbiddenDllSubstrings) {
        if ($dllLower.Contains($badDll)) {
            $failures.Add("Non-OS runtime DLL imported (must be 100% standalone): $dll")
        }
    }
    $tRva = if ($oft -ne 0) { $oft } else { $ft }
    $tOff = RvaToOff $b $secOff $numSec $tRva
    while ($tOff -ge 0 -and ($tOff + 8) -le $b.Length) {
        $thunk = [BitConverter]::ToUInt64($b, $tOff)
        if ($thunk -eq 0) { break }
        if (($thunk -band 0x8000000000000000) -eq 0) {
            $hintOff = RvaToOff $b $secOff $numSec ([uint32]($thunk -band 0xFFFFFFFF))
            $fn = ReadCString $b ($hintOff + 2)
            foreach ($f in $forbiddenApis) {
                if ($fn -like "*$f*") { $failures.Add("Forbidden anti-debug IAT import: $dll!$fn") }
            }
        }
        $tOff += 8
    }
    $impOff += 20
}
Write-Output ("Imported DLLs   : " + ($importedDlls -join ", "))

Write-Output "--- HYGIENE STRING CHECK ---"
$ascii = [System.Text.Encoding]::ASCII.GetString($b)
$utf16 = [System.Text.Encoding]::Unicode.GetString($b)
$forbiddenStrings = @(
    "BEGIN PRIVATE KEY",
    "CR1M_ADMIN_SECRET",
    "Software\Classes\CLSID",
    "PhysicalDrive",
    "www.microsoft.com",
    "C:\Users\",
    "c:\Users\",
    "C:/Users/",
    "c:/Users/"
)
if ($ExpectedApiHost -eq "cr1m.net") {
    $forbiddenStrings += "staging.cr1m.net"
}
foreach ($needle in $forbiddenStrings) {
    if ($ascii.Contains($needle) -or $utf16.Contains($needle)) {
        $failures.Add("Forbidden string found in binary: $needle")
    }
}

if ($ZipPath -and (Test-Path -LiteralPath $ZipPath)) {
    Write-Output "--- ZIP INTEGRITY CHECK ---"
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [System.IO.Compression.ZipFile]::OpenRead($ZipPath)
    try {
        $names = @($zip.Entries | ForEach-Object { $_.FullName })
        [Array]::Sort($names, [System.StringComparer]::Ordinal)
        $expectedNames = @("CR1M Pro.exe", "README.txt", "config.txt")
        [Array]::Sort($expectedNames, [System.StringComparer]::Ordinal)
        if (($names -join ",") -ne ($expectedNames -join ",")) {
            $failures.Add("Unexpected ZIP entries: $($names -join ', ')")
        }
        $exeEntry = $zip.GetEntry("CR1M Pro.exe")
        if ($exeEntry) {
            $ms = New-Object System.IO.MemoryStream
            $s = $exeEntry.Open()
            $s.CopyTo($ms)
            $s.Dispose()
            $sha = [System.Security.Cryptography.SHA256]::Create()
            $innerHash = ([BitConverter]::ToString($sha.ComputeHash($ms.ToArray())) -replace '-', '').ToLowerInvariant()
            $outerHash = (Get-FileHash -LiteralPath $ExePath -Algorithm SHA256).Hash.ToLowerInvariant()
            $sha.Dispose()
            $ms.Dispose()
            if ($innerHash -ne $outerHash) {
                $failures.Add("ZIP inner CR1M Pro.exe SHA-256 ($innerHash) != standalone EXE ($outerHash)")
            } else {
                Write-Output "ZIP inner EXE   : 1:1 SHA-256 MATCH ($innerHash)"
            }
        }
    } finally {
        $zip.Dispose()
    }
}

if ($failures.Count -gt 0) {
    Write-Output "=== PLAIN PE AUDIT FAILED ==="
    foreach ($f in $failures) { Write-Output "  [FAIL] $f" }
    exit 1
}

Write-Output "[PASS] Plain PE audit passed: GUI subsystem, GUARD_CF, standalone OS DLLs, valid CheckSum, full VersionInfo & resources, zero anti-debug/CLSID/leaks."
exit 0
