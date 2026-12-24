# CR1M Pro Mod (Source Available)

Native C++20 external engine optimizer for **World of Tanks Blitz PC** supporting Microsoft Store (`x64`), Steam (`x86` WOW64), and Wargaming Game Center (`x86` WOW64).

Official prebuilt releases are available at **[https://cr1m.net](https://cr1m.net)**.

---

## Why This Repository Is Public

CR1M Pro Mod modifies `wotblitz.exe` in memory at runtime to fix frame pacing, camera input scaling, and tank spotting hitches. Because unsigned native Windows binaries that touch game process memory are understandably scrutinized by players, the full engine, VRR, hardware audit, and client side verification source code is published here so anyone can inspect every single line and confirm:

- **Zero malware, spyware, keyloggers, or hidden network exfiltration.**
- **Zero gameplay cheats** (no aimbot, no ESP or wallhack, no dispersion, reload, or speed hacks, and no early spotting; spotting remains 100% server authoritative).
- **Clean, reversible runtime patches** with full backup and rollback support (`RevertModEffects`).

---

## What the Mod Actually Does

1. **CRM6.5 Hybrid High-Resolution WaitableTimer + PAUSE Frame Pacer & Hardware-Aware DX11 Pipeline (`src/engine/pacer.cpp`, `src/platform/vrr.cpp`):**
   - Unlocks the engine framerate limit cleanly up to a VRR safe ceiling (`<= 154 FPS`) adapted to the attached display refresh rate.
   - Replaces coarse integer `1000 / fps` + `Sleep()` frame pacing in `DAVA::EngineBackend::Run` (Loop B) with the **CRM6.5** hybrid pacer: wakes cleanly via a kernel `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` timer up to `1.4 ms` before the frame deadline, then finishes with sub-microsecond `QueryPerformanceCounter` + hardware `PAUSE` (`F3 90`) precision, with dynamic `50 ms` stall-guard re-anchoring and automatic pure `QPC + PAUSE` fallback if high-resolution timers are unavailable (never falling back to coarse `15.625 ms` timers and never hooking `IDXGISwapChain::Present`).
   - Automatically selects the optimal DX11 presentation pipeline per GPU & OS:
     - **NVIDIA GPUs (Desktop & Hybrid Laptops) & Windows 10 / Pre-22H2:** Forces `DAVA::IsRunningOnWin10()` to return `true` for DX11 Flip Model (`DXGI_SWAP_EFFECT_FLIP_DISCARD`) with strict zero-touch on `SwapEffectUpgradeEnable` and zero MPO changes.
     - **AMD GPUs on Windows 11 22H2+ (`Build >= 22621`):** Leaves `DAVA::IsRunningOnWin10()` unpatched and verifies Windows 11 **OS Flip Upgrade** (`SwapEffectUpgradeEnable`, bit-0 preserving) so DWM promotes the swapchain cleanly to native FreeSync/VRR without `Composed: Flip` jitter, with automatic fallback to `rWin10` if registry policy blocks OS Flip, 1-key `[R]` clean relaunch on stale attach, and an AMD-Win11-only `[F]` interactive pipeline toggle.
2. **Precision 1:1 Linear Mouse Aim (`src/engine/patcher_x64.cpp`, `src/engine/patcher_x86.cpp`):**
   - Bypasses the 2 frame mouse velocity smear filter in `BattleCamera::Rotate` while preserving Right Click Free Look and live FOV scaling.
   - Locks the camera acceleration factor (`addss` to `movss`) to an invariant `1.0f`.
   - Removes `roundf` step quantization and redirects the hardcoded `0.1°` camera snap deadzone in `BattleCamera::Update` and `BattleCamera::UpdateRotation` to `0.0°`.
3. **Tank Spotting & First Spot Camouflage Hitch Reduction (`src/engine/patcher_*.cpp`):**
   - Deduplicates redundant `SilhouetteSystem` material rebuild passes on spot and respot (`SilVisDup`, `SilAddDedup`, `SilAddTail`).
   - NOPs `CamouflageApplier::RemoveCamouflageFlags` / `RestoreCamouflageFlags` around `PreBuildMaterials` in `GameScene::PrecacheTankModel` so camouflaged shaders compile during battle load instead of stalling on first spot.
   - Live self heals deprecated `RemoveEntity` cache patches (`SilKeepCacheHeal`) to prevent tank destruction freezes.
4. **Hardware Topology, Display EDID VRR & OS Scheduling (`src/platform/vrr.cpp`, `src/engine/patcher_x86.cpp`):**
   - Determines the active high-performance rendering GPU via `IDXGIFactory1` -> `IDXGIFactory6::EnumAdapterByGpuPreference(DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE)` with live process UMD verification (`nvwgf2um*`/`nvldumd*` vs `amdxx*`/`atidxx*`/`aticfx*`/`amdxc*`), preventing Ryzen iGPU + NVIDIA dGPU desktop/laptop collisions.
   - Reads primary monitor EDID hardware VRR capabilities via `QueryDisplayConfig` (DisplayID 2.0 FreeSync, CTA 861 FreeSync VSDB, HDMI 2.1 VRR VSDB, and EDID 1.4 DisplayPort Adaptive Sync) so fixed refresh panels are never prompted unnecessarily.
   - Audits Windows DirectX VRR, DXGI Tearing, multi-monitor AMD FreeSync (via ADLX, skipped entirely on Ryzen + NVIDIA desktops), and NVIDIA VRR / GSync (via NVAPI DRS, catching both `OFF` and `FULLSCREEN ONLY` on VRR capable direct displays), with automatic Hybrid Optimus and MSHybrid safety and optional one key launch of NVIDIA App, NVIDIA Control Panel, or AMD Adrenalin.
   - Configures per EXE DirectX GPU preferences (`UserGpuPreferences`), disables GameDVR, disables Win11 power and timer throttling, boosts game process and main + render threads (`THREAD_PRIORITY_HIGHEST`, explicitly excluding `libcef.dll` threads via `NtQueryInformationThread`), and maintains a lightweight 1 Hz Priority Guard while the launcher window remains open.
5. **Client Verification, Signed OTA Updates & 15 Minute Free Test Drive (`src/auth/`):**
   - Uses an embedded RSA 2048 public key (zero private secrets in the client) to verify signed offline receipts bound to a BIOS update safe physical silicon fingerprint, with signed fail open status checks and a 15 minute Free Test Drive.
   - Runs a zero latency background check against `GET https://cr1m.net/api/client/release` (RSA 2048 signed release manifest) so users can update in place with one keypress (`U` + `ENTER`, verified via PE64 header + Windows CNG SHA 256 + atomic `MoveFileExW` swap, zero shell scripts) whenever a new build drops.

---

## Update Log

### v2.6.2 (2026 12 24)
* **Read Only Core Signature Preflight & Zero Patch Trial Gate (`include/cr1m/patcher.hpp`, `src/engine/patcher_x64.cpp`, `src/engine/patcher_x86.cpp`, `src/main.cpp`):**
  * Separated read only AOB resolution (`ResolvePatchSitesX64` / `ResolvePatchSitesX86`) from target memory patching so Free Test Drive verifies core FPS and Frame Pacer signatures read only and acquires a confirmed server trial lease (`BeginServerTrialSession`) BEFORE writing a single byte to `wotblitz.exe` or Windows Registry.
  * If a game update breaks core signatures or the server declines a trial lease, `0` bytes are patched, `0` registry tweaks are applied, and `0` trial minutes are consumed.
* **Hardened Free Test Drive Integrity, Fallback HWID & Automatic `426` OTA Prompts (`src/auth/hwid.cpp`, `include/cr1m/trial.hpp`, `src/auth/trial.cpp`, `src/auth/license.cpp`, `src/auth/trial_watchdog.cpp`):**
  * Tightened `SpoofReport::hasTrialBlockFlag()` to block Test Drive when firmware SMBIOS reads fail (`regVsSmbiosMismatch || smbiosReadFailed`) while keeping `CR1M_HWID_CORE_V3` and `CR1M_HWID_CORE_V3_MG` hash formulas 100% unchanged for all existing licensed customers.
  * Reports `fallbackHwid: true` on generic SMBIOS boards for tighter server per IP trial caps, handles `blockedByIpLimit` without overwriting local `trial.state`, adds immediate `U + ENTER` verified OTA self update prompting on HTTP `426 UPDATE_REQUIRED`, and updates console purchase links to canonical `https://cr1m.net/buy`.

### v2.6.1 (2026-12-16)
- **GPU-Independent HWID V3 & Zero-Lockout Hybrid Laptop Licensing (`src/auth/hwid.cpp`, `src/auth/license.cpp`, `src/core/util.cpp`):**
  - Decoupled core hardware binding (`CR1M_HWID_CORE_V3`) from DXGI GPU enumeration (`CPU + SMBIOS` anchor with `MachineGuid` fallback only when SMBIOS lacks valid board/UUID tokens), permanently eliminating false `HWID_MISMATCH` lockouts on hybrid iGPU/dGPU laptops and GPU upgrades.
  - Enumerates up to 4 deduplicated legacy DXGI adapters (+ `NO_DXGI_GPU`) for automatic, zero-touch `v2.6.0 -> v2.6.1` migration and server-signed `upgradedReceipt` sync while keeping 100% offline backward compatibility with all existing paid `CR1M-V2` receipts.
  - Added 4-slot self-healing offline receipt persistence (`%APPDATA%\CR1M_Pro_Mod\license.key`, `%LOCALAPPDATA%\CR1M_Pro_Mod\license.key`, `%PROGRAMDATA%\CR1M_Pro_Mod\license.key`, and `HKCU\Software\CR1MPro\LicenseReceipt`), automatic `FILE_ATTRIBUTE_READONLY` clearing on atomic writes, hardened license paste normalization (stripping BOM, RTL/bidi/ZWSP marks, NBSP, Unicode dashes `U+2010..U+2015`/`U+2212`, spaces, and dashless 16-char keys), and clear unified-launcher messaging.
- **Crash-Proof `CM70` 2-Page W^X Pacer, Lock-Free Safe Revert & `[R]` Clean Vanilla Restart (`src/engine/pacer.cpp`, `src/engine/patcher_*.cpp`, `src/engine/aob.cpp`, `src/auth/trial_watchdog.cpp`, `src/main.cpp`):**
  - Upgraded the strict W^X 2-page cave to **`CM70`** (`0x30374D43`) with a 4-instruction lock-free atomic 64-bit `leaseQpc` read loop on `x86` (eliminating torn reads across QPC rollover and live license upgrades), 32-bit unsigned wrapping for `>2 GiB` `/LARGEADDRESSAWARE` `x86` re-attach, and seamless live hot-upgrades from `CM69`/`CM68`/`CM67`/`CM66`/`CM65` caves carrying over original FPS limits and `.data` pointers.
  - Replaced frozen `.text` rollback in `RevertModEffects` with a 100% lock-free, zero-crash RW revert (zero `ScopedProcessFreeze`, zero `VirtualProtectEx`, zero `.text` overwrites): cleanly drops `targetFps`, `x86` `SwitchT`, and `*fpsLimVa` to safe stock `60 FPS` (`30` if user ran at 30), zeroes `ticksPerFrame` (stock `Sleep` fallback), restores Aim Snap (`0.1f`), resets Win11 `ProcessPowerThrottling` (`0x5 -> 0x0`), restores `NORMAL_PRIORITY_CLASS` + `THREAD_PRIORITY_NORMAL`, and releases `timeEndPeriod(1)` / `SetThreadExecutionState(ES_CONTINUOUS)` so Blitz stays running safely to finish the match.
  - Gated `AcquireHighResTimerPeriod()` (`timeBeginPeriod(1)`) strictly behind valid auth + initialized game process so expired/reopened terminals never leak a 1 ms timer boost; at `00:00`, cleanly restarts the terminal into `--trial-ended` offering one-key `[R]` to relaunch Blitz cleanly in stock vanilla mode or paste a `CR1M-XXXX-XXXX-XXXX` key to unlock live with zero restart.
- **Hardened Server-Authoritative 15-Minute Free Test Drive (`src/auth/trial.cpp`, `src/auth/trial_watchdog.cpp`, `src/auth/license.cpp`):**
  - Splits Test Drive discovery into zero-write `peek` + post-patch `begin` tracked leases with 180 s offline grace, monotonic `max(Tick, QPC, Wall)` tracking, dual local state (`trial.state` + `HKCU\Software\CR1MPro\TrialState`), single-instance mutex (`Local\CR1M_Pro_Mod_Instance_v1`), race-free `ConsoleCtrlHandler` sub-second clean close (`end: true`, zero penalty), standalone RSA-2048 revocation tombstone verification, and a Temp-ZIP extraction tip.

### v2.6.0 (2026-12-14)
- **100% Plain, Reproducible Public-Source Releases (`build_release.ps1`, `scripts/verify_plain_pe.ps1`, `.github/workflows/verify-release-build.yml`):**
  - Official `CR1M Pro.exe` releases are now compiled directly from this public repository with **zero encryption, zero packers, and zero anti-debug code**.
  - Added compile-time Windows resources (`resources/cr1m.rc`, `resources/cr1m.manifest`, `resources/cr1m_icon.ico`), Control Flow Guard (`-mguard=cf` / `--guard-cf`), ASLR/DEP/High-Entropy VA, deterministic PE CheckSum sealing, matching `OriginalFilename = "CR1M Pro.exe"`, and deterministic ZIP timestamps.
  - Published `build_release.ps1` and a public GitHub Actions verification workflow so anyone can verify bit-for-bit that the official `SHA-256` on `https://cr1m.net` was built directly from the tagged public source commit (with zero binaries uploaded to GitHub).
- **Strict W^X 2-Page `CM66` Frame Pacer & Zero `RWX` Allocations (`src/engine/pacer.cpp`, `src/engine/aob.cpp`, `src/engine/patcher_*.cpp`):**
  - Upgraded the hybrid WaitableTimer + PAUSE frame pacer cave (`CM66`) to a strict 2-page W^X layout: Page 0 (`0x0000`, `PAGE_READWRITE`) stores mutable frame counters, target FPS, and trial lease; Page 1 (`0x1000`, `PAGE_EXECUTE_READ`) holds immutable executable code (including a dynamic `x86` `SwitchT` trampoline reading target FPS from Page 0).
  - Replaced transient `PAGE_EXECUTE_READWRITE` transitions during frozen `.text` patching/rollback with `PAGE_READWRITE` -> `oldProt`, eliminating all `RWX` memory protections across the entire binary while maintaining seamless live upgrades from legacy `CM65`/`CM64`/`CRM5` caves.
- **Minimal Clean Footprint & Server-Backed Free Test Drive (`src/auth/trial.cpp`, `src/auth/hwid.cpp`, `src/core/util.cpp`, `src/platform/vrr.cpp`):**
  - Moved 15-minute Free Test Drive tracking to lightweight `POST https://cr1m.net/api/trial/start` and `/api/trial/sync` calls keyed strictly by a one-way `SHA-256` hardware hash, plus a single normal visible `%APPDATA%\CR1M_Pro_Mod\trial.state` file.
  - Removed all `Software\Classes\CLSID` registry writes, all hidden files outside `%APPDATA%\CR1M_Pro_Mod\`, raw `\\.\PhysicalDrive0` access, hypervisor/VM detection probes, zero-fill log shredding, and `www.microsoft.com` requests while preserving 100% offline compatibility with all existing paid `CR1M-V2` licenses.
  - Hardened AMD ADLX / NVIDIA NVAPI driver DLL loading with `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`.

### v2.5.0 (2026-12-10)
- **CRM6.5 Hybrid High-Resolution WaitableTimer + PAUSE LoopB Pacer (`src/engine/pacer.cpp`):**
  - Replaced pure spin-waiting with a hybrid kernel `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` + `1.4 ms` `QPC + PAUSE` spin-tail cave (`CM65`, `0x80`-byte header) that achieves sub-millisecond frame-time consistency even under `NORMAL_PRIORITY_CLASS` contention while drastically reducing CPU spin heat and preventing DWM/render-thread starvation.
  - Added dynamic `50 ms` stall-guard re-anchoring (`clamp(qpcFreq / 20, 50000, 0x7FFFFFFF)`) to eliminate post-hitch / Alt-Tab catch-up bursts across all QPC frequencies (`10 MHz`, `24 MHz`, etc.), with strict zero fallback to coarse `flags=0` `15.625 ms` WaitableTimers and zero `IDXGISwapChain::Present` hooking (keeping VSync `SyncInterval = 1` intact).
  - Supports seamless live in-place upgrades from legacy `CRM4` / `CRM5` / `v2.4` / `CM61..CM64` caves and in-place `HYBRID` <-> `SPIN` switching (`PacerMode=AUTO|HYBRID|SPIN` or `--pacer=auto|hybrid|spin`).
- **Fail-Proof NVIDIA & AMD Display Pipeline Architecture (`src/platform/vrr.cpp`, `src/main.cpp`):**
  - **Strict NVIDIA Zero-Touch:** Resolves the true high-performance rendering GPU via `IDXGIFactory1` -> `IDXGIFactory6::EnumAdapterByGpuPreference` + prefix-matched live UMD verification (`nvwgf2um*`/`nvldumd*` including Win11 CFG variants). NVIDIA rigs keep the proven `rWin10` DX11 Flip Model path, never write `SwapEffectUpgradeEnable`, never touch MPO (`OverlayTestMode`), and never load `amdadlx64.dll` on Ryzen iGPU + NVIDIA desktops (while still auditing ADLX panel FreeSync on Ryzen + NVIDIA MSHybrid laptops and flagging live GPU mismatch on attach).
  - **Self-Healing AMD Win11 22H2+ OS Flip Upgrade (`Build >= 22621`):** Preserves native `DAVA::IsRunningOnWin10()` and enforces bit-0-preserving `SwapEffectUpgradeEnable` (`1`/`257` preserved; missing/`0`/`256` self-healed to `1` per-exe, global filled only when missing or user-confirmed `[Y]` if explicitly `0`) with per-exe-over-global precedence validation (`IsOsFlipEffectivelyEnabled`) and automatic fallback to `rWin10` if registry writes fail.
  - **Unified 3-Store Clean Relaunch (`[R]`) & AMD Win11 Pipeline Toggle (`[F]`):** Detects stale attach, GPU mismatch, or legacy `rWin10` patches across Microsoft Store, Steam, and WGC with a pre-verified `CanLaunchStore` safeguard before termination, and adds an AMD-Win11-only `[F]` interactive pipeline switcher in `[Priority Guard Active]` plus `DisplayPipeline=AUTO|FLIP|OS_UPGRADE` (`--pipeline=...`).
- **Thread-Safe Patching, `libcef`-Safe Scheduling & MS Store 11.22 Re-Attach Fix (`src/engine/aob.cpp`, `src/engine/patcher_*.cpp`):**
  - Upgraded `ScopedProcessFreeze` with IP-guarded suspension checking every target thread's `RIP`/`EIP` against all 9 multi-byte patch ranges before writing or reverting bytes.
  - Added `libcef.dll` thread start-address filtering (`OpenThread(THREAD_QUERY_INFORMATION)` + `NtQueryInformationThread(class 9)`) to dual-thread (`main` + `render`) priority boosting and added a lightweight 1 Hz **Priority Guard** while the console remains open.
  - Fixed MS Store `x64` `11.22.235.0` re-attach `SetFps` resolution with a dedicated 11.22 Tier-1 fallback AOB plus a structural `GetFps -> SetFps` caller-pair resolver, and generalized `x86` 54-byte `UpdRoundf` register handling (`(modrm & 0xC7) == 0x44`).
  - Streamlined `[SUCCESS]` console output to a single clean confirmation line (`[SUCCESS] All engine optimizations are applied`).

### v2.4.0 (2026 11 25)
- **Three Tier Update Resilient Signature Engine:** Added hardened register tolerant Tier 1 AOBs, Tier 2 structural resolvers anchored on `KERNEL32!Sleep` IAT xrefs + `1000 / idiv`, call graphs, `.rdata` `0.0f` scans, and dynamic `x86` epilogue calculation, plus Tier 3 fail open RSA 2048 signed remote signature hotfix manifests with per architecture anti rollback caching.
- **Full World of Tanks Blitz 11.22 Support Across All Three PC Editions:**
  - **Microsoft Store (`x64` `11.22.235.0`):** Supported REX prefixed `idiv` (`41 F7 FE`) and shifted `cmovl` register allocation in both Tier 1 and Tier 2 `x64_LoopB` resolvers.
  - **Steam (`x86` `11.22.0.1379`) & WGC (`x86` `11.22.0.30`):** Supported XMM register shifts on `UpdSnap1`/`UpdSnap3`, both 48 byte and 54 byte `xmm1` stack spilled `UpdRoundf` layouts (preserving pitch stack data and idempotent re attach), and dual site split `UpdRotSnap` + `UpdRotSnap2`.
- **Zero Latency Signed OTA Self Updater:** Background release check runs in parallel with `[1/5]` and `[2/5]` (0 ms overhead when current), prompts `[U] Update Now / [ENTER] Skip` right before `[3/5]` for both Licensed and Test Drive users (and keeps `U` available at the end prompt), verifies RSA 2048 + exact byte length + PE64 + Windows CNG SHA 256, swaps atomically via native `MoveFileExW`, relaunches via `CreateProcessW` preserving CLI arguments, and retries `.old` cleanup cleanly on next start.
- **Primary Monitor Hardware VRR / GSync / FreeSync Detection:** Added fast native `QueryDisplayConfig` + primary EDID VRR range detection (`Display VRR Cap`), suppressed prompts on fixed refresh displays, detected NVIDIA `FULLSCREEN ONLY` (`1`) vs `FULLSCREEN + WINDOWED` (`2`) on VRR capable direct displays, and added `[O]` shortcut to open NVIDIA App, NVIDIA Control Panel, or AMD Adrenalin.
- **Interactive Client Switcher & Safeguards:** Replaced the static exit pause with an interactive client switcher (`Press ENTER to close or press a letter (M / S / W) to launch a different client`), added honest per subsystem status (`[SUCCESS]` / `[PARTIAL]` / `[FAILED]`) with a direct `cr1m.net` update link, and added a Free Test Drive partial guard that reverts hooks with 0 minutes consumed if core engine or pacer signatures mismatch.

### v2.3
- Published the modular 14 header / 15 source C++20 source available transparency mirror with Pure User Mode QPC frame pacing (`<= 154 FPS`), 1:1 linear mouse aim, tank spotting hitch reduction, Hybrid Optimus VRR preflight, and RSA 2048 offline receipt verification.

---

## Transparency, Network Activity & Antivirus Disclosure

- **Exact Network Activity (1 HTTPS host only — `https://cr1m.net`, zero telemetry or analytics):**
  - `POST /api/license/activate`: first-time license binding using a one-way `SHA-256` hardware hash (`src/auth/license.cpp`).
  - `POST /api/license/status`: lightweight fail-open RSA-2048 signed revocation check when online (offline launches work cleanly without internet).
  - `POST /api/trial/start` and `POST /api/trial/sync`: 15-minute Free Test Drive remaining-time check and periodic/exit monotonic sync keyed strictly by one-way `SHA-256` hardware hash (`src/auth/trial.cpp`). Paid licenses never call trial endpoints.
  - `GET /api/client/release` (disabled with `--no-ota`) and user-confirmed `/releases/*.exe` download: RSA-2048 signed OTA update discovery and binary download only when the user explicitly presses `U` + `ENTER`.
  - `GET /api/client/sigs`: RSA-2048 signed signature hotfix rules (queried only if a local game update shifts an AOB signature).
  - Zero third-party hosts, zero background services, zero scheduled tasks, zero crash telemetry, and zero account/file uploads.
- **Why Antivirus Heuristics May Scrutinize External Game Optimizers:**
  - `OpenProcess` / `NtSuspendProcess` / `VirtualAllocEx` (`PAGE_READWRITE` -> `PAGE_EXECUTE_READ`, strict W^X, zero `RWX`) / `WriteProcessMemory` (`src/engine/aob.cpp`, `src/engine/pacer.cpp`, `src/engine/patcher_*.cpp`): used strictly to pause `wotblitz.exe` for ~1 ms, apply verified engine fixes, and place the 2-page W^X frame-pacer cave.
  - `GetSystemFirmwareTable('RSMB')` (`src/auth/hwid.cpp`): read-only SMBIOS query used strictly to compute a local one-way `SHA-256` hardware fingerprint for license binding.
  - `WinHttpReadData` / `MoveFileExW` / `CreateProcessW` (`src/auth/license.cpp`): used strictly when the user explicitly presses `U` to install an RSA-2048 and Windows CNG `SHA-256` verified update in place from `https://cr1m.net` (zero `cmd.exe`, `powershell.exe`, or batch scripts).
- **Windows Registry & Local State (Zero Startup, Zero `CLSID`, Zero Hidden Files):**
  - Performance tuning writes `HKCU\Software\Microsoft\DirectX\UserGpuPreferences` (`GpuPreference=2` and `VRROptimizeEnable=1`; `SwapEffectUpgradeEnable` is written **only** on AMD Windows 11 22H2+ and never modified on NVIDIA GPUs — **MPO / `OverlayTestMode` is never read or modified**), writes `HKCU\System\GameConfigStore` (`GameDVR`), reads primary monitor EDID bytes read-only from `HKLM\SYSTEM\CurrentControlSet\Enum\DISPLAY\...\Device Parameters\EDID` (`src/platform/vrr.cpp`), and uses `HKCU\Software\CR1MPro` for redundant offline license receipt backup, local trial state, and signed revocation tombstones.
  - Local app files live strictly inside `%APPDATA%\CR1M_Pro_Mod\` (`license.key`, `language.cfg`, `trial.state`, signed signature cache) with optional redundant offline `license.key` backup mirrors in `%LOCALAPPDATA%\CR1M_Pro_Mod\` and `%PROGRAMDATA%\CR1M_Pro_Mod\` — zero hidden attributes, zero `CLSID` keys, and zero startup persistence.
  - User-confirmed OTA updates write a temporary `.new` file and rename the prior binary to `.old` next to the executable during atomic swap; the relaunched binary automatically deletes `.old` on startup.
- **EULA Notice:** Although CR1M Pro Mod is strictly performance and bugfix oriented with zero cheat features, modifying game memory at runtime may conflict with Wargaming's EULA. Use at your own discretion.

---

## Repository Layout

```text
include/cr1m/
  build_config.hpp   # Toolchain, C++20, and compile time configuration guards
  auth_proof.hpp     # Move only authorization capability token
  win_runtime.hpp    # Win32 / NT process & memory helpers
  util.hpp           # UTF8/UTF16, JSON, atomic file I/O, hex & constant time helpers
  i18n.hpp           # Auto detected EN/RU console localization
  config.hpp         # config.txt parser
  hwid.hpp           # Silicon fingerprint (CPUID/SMBIOS/DXGI) & spoofer audit
  auth.hpp           # RSA 2048 receipt, status, hotfix manifest & signed OTA updater
  trial.hpp          # 15 minute Free Test Drive & live rollback watchdog
  vrr.hpp            # Primary EDID VRR parser, GPU topology, DXGI/ADLX/NVAPI & GPU apps
  clients.hpp        # MS Store (x64), Steam (x86), and WGC (x86) discovery/launch
  aob.hpp            # Single read AOB scanner, PE/IAT structural & manifest rule parsers
  pacer.hpp          # CRM6.5 Hybrid WaitableTimer + PAUSE x64/x86 code cave emitters
  patcher.hpp        # System priority tweaks, rollback, and x64/x86 engine patchers

src/
  core/              # win_runtime.cpp, util.cpp, i18n.cpp, config.cpp
  auth/              # hwid.cpp, license.cpp, trial.cpp, trial_watchdog.cpp
  platform/          # vrr.cpp, clients.cpp
  engine/            # aob.cpp, pacer.cpp, patcher_x64.cpp, patcher_x86.cpp
  main.cpp           # Startup OTA gate, preflight, patching & interactive client switcher
```

---

## Official Reproducible Builds & Licensing

- **Platform:** Windows 10/11 x64, written in C++20 (`llvm-mingw-20261117-ucrt-x86_64`, Clang 23.1.6; also supports MSVC x64).
- **Verify Official Builds Yourself:** Official prebuilt binaries are distributed exclusively via **[https://cr1m.net](https://cr1m.net)** (zero binaries are hosted on GitHub). To reproduce the official `SHA-256` locally on your own Windows PC for personal audit under License Section 1(b):
  ```powershell
  winget install --id MartinStorsjo.LLVM-MinGW.UCRT --version 20261117 --exact
  powershell -NoProfile -ExecutionPolicy Bypass -File .\build_release.ps1
  ```
  Every release tag also runs `.github/workflows/verify-release-build.yml` on Microsoft-hosted `windows-latest` runners, printing the exact matching `SHA-256` publicly in the GitHub Actions build summary without uploading binaries.
- **License:** Governed by the **[CR1M Source Available License v1.0](LICENSE)**. You may inspect, audit, and compile this source code strictly for personal noncommercial use on your own PC. **Redistributing compiled binaries, modified builds, or forks (free or paid) is strictly prohibited.**
- **Read-Only Source Mirror & Support:** This repository is a read-only source transparency mirror and does not accept unsolicited pull requests. For bug reports, security disclosures, or licensing questions, contact **[support@cr1m.net](mailto:support@cr1m.net)** (see [SECURITY.md](SECURITY.md)).
