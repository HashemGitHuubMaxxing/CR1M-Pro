# CR1M Pro Mod

**Native Rust Direct2D desktop companion & C++20 performance, frame pacing, and mouse aim optimizer for World of Tanks Blitz PC.**

> **Official Downloads:** Prebuilt releases are distributed exclusively at **[https://cr1m.net](https://cr1m.net)**.
> No compiled executables are uploaded to GitHub. Every release since `v2.6.0` is **100% plain, unencrypted, and bit for bit reproducible** from this public source code.

---

### Quick Navigation

* [At a Glance](#at-a-glance)
* [Why This Code Is Public](#why-this-code-is-public)
* [What the Mod Improves](#what-the-mod-improves)
* [Getting Started & Controls](#getting-started--controls)
* [Release History](#release-history)
* [Privacy, Network & Antivirus Transparency](#privacy-network--antivirus-transparency)
* [Verify Official Builds Yourself](#verify-official-builds-yourself)
* [Repository Layout](#repository-layout)
* [License & Support](#license--support)

---

## At a Glance

| Category | Details |
| :--- | :--- |
| **Supported Editions** | Microsoft Store / Xbox App (`x64`), Steam (`x86`), and Wargaming Game Center (`x86`) from one single executable |
| **Platform** | Windows 10 and Windows 11 (`x64`) |
| **Core Improvements** | Display adaptive VRR safe frame pacing (up to `225 FPS`), crisp 1:1 mouse aim, reduced tank spotting stutters, live Windows VRR check & GPU control panel access |
| **Try Before Buying** | Includes a **15 minute Free Test Drive** inside the exact same `CR1M Pro.exe` binary |
| **Official Website** | **[https://cr1m.net](https://cr1m.net)** (buy or recover keys at **[https://cr1m.net/buy](https://cr1m.net/buy)**) |
| **Desktop UI & System Tray** | Lightweight native Rust Direct2D companion window (Dark & Light modes) with 1 click preferred client launch from the Windows system tray and an optional hidden Advanced toggle for Classic CMD terminal view |
| **Build Integrity** | Zero encryption, zero packers, zero obfuscation, verified on public GitHub Actions (`windows-latest`) |

---

## Why This Code Is Public

CR1M Pro Mod applies targeted runtime fixes to `wotblitz.exe` in memory to solve frame pacing jitter, mouse aim smoothing, and spotting hitches. Because players rightly scrutinize any native Windows tool that touches game memory, the full client source code is published here for complete transparency:

* **Zero Malware or Spyware:** No keyloggers, no screen capture, no file snooping, and no hidden background services or startup entries.
* **Zero Gameplay Cheats:** No aimbot, no wallhack or ESP, no reload/dispersion/speed hacks, and no early spotting (spotting remains 100% server authoritative).
* **Safe & Reversible:** Every runtime change is clean and reversible. If your Free Test Drive ends mid match, `RevertModEffects` returns Blitz safely to stock `60 FPS` without crashing your match.
* **Verifiable Official Binaries:** You can compile this repository yourself on Windows and confirm an exact `SHA-256` match against the official download from `https://cr1m.net`.

---

## What the Mod Improves

### 1. Smooth, Consistent Frame Pacing (Up to `225 FPS`)

* **Adapts to Your Monitor:** Unlocks the engine framerate cleanly up to a permanently enforced VRR safe ceiling (`<= 225 FPS`) tuned to your active display refresh rate (e.g. `114 FPS` on `120 Hz`, `136 FPS` on `144 Hz`, `154 FPS` on `165 Hz`, `172 FPS` on `180 Hz`, `225 FPS` on `240+ Hz`) and automatically adapts live if you switch monitors or refresh rates.
* **Eliminates Micro Stutter & Frame Spikes:** Replaces Blitz's coarse integer `Sleep()` timer loop with a high precision hybrid frame pacer that keeps frame times rock steady without wasting 100% CPU or starving Windows Desktop Window Manager (DWM).
* **No Post Hitch Speedups:** Automatically re anchors timing after loading screens or Alt Tab pauses so you never get awkward catch up frame bursts.
* **GPU & Windows Aware Display Pipeline:** Automatically chooses the cleanest DirectX 11 presentation path for your exact GPU and Windows version:
  * **NVIDIA GPUs (Desktop & Hybrid Laptops) & Windows 10:** Uses the proven DX11 Flip Model path while strictly leaving Windows `SwapEffectUpgradeEnable` and MPO settings completely untouched.
  * **AMD Radeon GPUs on Windows 11 22H2+:** Uses native Windows 11 OS Flip Upgrade to eliminate FreeSync jitter, with automatic fallback if blocked by Windows policy and a one key `[F]` interactive toggle.

<details>
<summary><strong>Under the hood:</strong> Frame pacer & DirectX 11 pipeline details</summary>

* **Files:** `src/engine/pacer.cpp`, `src/platform/vrr.cpp`, `src/engine/patcher_x64.cpp`, `src/engine/patcher_x86.cpp`
* **CRM6.5 / `CM70` Strict W^X 2 Page Cave:** Allocates Page 0 (`PAGE_READWRITE`) for counters, FPS target, and trial lease state, and Page 1 (`PAGE_EXECUTE_READ`) for immutable executable pacing code (zero `RWX` memory anywhere).
* **Hybrid Precision Timing:** Wakes cleanly via `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` up to `1.4 ms` before each frame deadline, then finishes with sub microsecond `QueryPerformanceCounter` + hardware `PAUSE` (`F3 90`). Falls back cleanly to pure `QPC + PAUSE` if high resolution timers are unavailable (never falling back to coarse `15.625 ms` timers and never hooking `IDXGISwapChain::Present`).
* **Stall Guard & Live Upgrades:** Dynamically computes a `50 ms` stall guard across all QPC clock rates (`10 MHz`, `24 MHz`, etc.), uses a lock free atomic 64 bit read loop on `x86`, and upgrades older running caves (`CM65`..`CM69`) in place without restarting the game.

</details>

---

### 2. Crisp 1:1 Linear Mouse Aim

* **Removes Input Smear:** Bypasses Blitz's 2 frame mouse velocity smoothing filter so crosshair movement tracks your hand immediately.
* **Consistent Sensitivity at High FPS:** Locks the camera acceleration multiplier to an exact `1.0f` so aim speed never feels sluggish or floaty as framerate changes.
* **No Tiny Aim Deadzones:** Eliminates step rounding and removes the hardcoded `0.1°` micro snap deadzone, making fine pixel adjustments in Sniper view effortless.
* **Preserves Native Controls:** Keeps Right Click Free Look and live FOV scaling working normally.

<details>
<summary><strong>Under the hood:</strong> Camera & mouse aim patch sites</summary>

* **Files:** `src/engine/patcher_x64.cpp`, `src/engine/patcher_x86.cpp`
* Bypasses the 2 frame velocity smear filter inside `BattleCamera::Rotate`.
* Converts camera acceleration scaling (`addss` to `movss`) to an invariant `1.0f`.
* Removes `roundf` step quantization and redirects the `0.1°` snap threshold in `BattleCamera::Update` and `BattleCamera::UpdateRotation` to `0.0°`.

</details>

---

### 3. Smoother Tank Spotting (Reduced First Spot Hitches)

* **Eliminates Spotting Freezes:** Prevents duplicate silhouette material rebuild passes whenever enemy tanks are spotted or respotted.
* **Precompiles Camo Shaders Early:** Compiles camouflaged tank shaders during battle loading instead of stalling your screen on the first spot of a match.
* **Protects Against Destruction Freezes:** Automatically self heals deprecated entity cache patches if detected during live re attach.

<details>
<summary><strong>Under the hood:</strong> Spotting & shader hitch fixes</summary>

* **Files:** `src/engine/patcher_x64.cpp`, `src/engine/patcher_x86.cpp`
* Deduplicates redundant `SilhouetteSystem` material rebuilds (`SilVisDup`, `SilAddDedup`, `SilAddTail`).
* NOPs `CamouflageApplier::RemoveCamouflageFlags` and `RestoreCamouflageFlags` around `PreBuildMaterials` in `GameScene::PrecacheTankModel`.
* Live self heals deprecated `RemoveEntity` cache patches (`SilKeepCacheHeal`).

</details>

---

### 4. Automatic GPU, Monitor VRR & Windows Priority Tuning

* **Smart Hybrid Laptop Detection:** Accurately identifies your true high performance GPU (even on Ryzen iGPU + NVIDIA dGPU desktops and Optimus/MSHybrid laptops) so the game never accidentally runs on the wrong adapter.
* **Real Monitor VRR Check:** Reads your primary monitor's hardware EDID directly to check whether your panel supports FreeSync, G SYNC, or HDMI 2.1 VRR. Fixed refresh monitors are never bothered with unnecessary VRR prompts.
* **Guided GPU App Shortcuts:** If your monitor supports VRR but it is turned off (or set to Fullscreen Only on NVIDIA), offers a one key `[O]` shortcut to open NVIDIA App, NVIDIA Control Panel, or AMD Adrenalin.
* **Cleaner Windows Scheduling:** Sets high performance GPU preference for `wotblitz.exe`, disables GameDVR and Windows 11 power throttling, boosts the main game and render threads (while excluding embedded Chromium `libcef.dll` browser threads), and maintains a lightweight `1 Hz` Priority Guard while open.

<details>
<summary><strong>Under the hood:</strong> Hardware topology, EDID & OS scheduling</summary>

* **Files:** `src/platform/vrr.cpp`, `src/engine/patcher_x86.cpp`, `src/main.cpp`
* Resolves the active high performance GPU via `IDXGIFactory1` / `IDXGIFactory6::EnumAdapterByGpuPreference(DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE)` cross checked against live UMD modules (`nvwgf2um*`/`nvldumd*` vs `amdxx*`/`atidxx*`/`aticfx*`/`amdxc*`).
* Parses primary monitor EDID via `QueryDisplayConfig` (DisplayID 2.0 FreeSync, CTA 861 FreeSync VSDB, HDMI 2.1 VRR VSDB, and EDID 1.4 DisplayPort Adaptive Sync).
* Audits Windows DirectX VRR, DXGI Tearing, multi monitor AMD FreeSync (ADLX, skipped on Ryzen + NVIDIA desktops), and NVIDIA G SYNC / VRR (NVAPI DRS).
* Filters `libcef.dll` threads using `NtQueryInformationThread` before applying `THREAD_PRIORITY_HIGHEST`.

</details>

---

### 5. Hardware Free Online Seat Licensing, Safe Updates & 15 Minute Free Test Drive

* **One Executable for Everything:** Use the same `CR1M Pro.exe` for the 15 minute Free Test Drive or lifetime licensed play. You can even paste a license key live mid session to unlock without restarting Blitz.
* **Hardware Free DPAPI + ECDSA P-256 Identity:** Paid licenses never read motherboard, CPU, or GPU serials. Activation uses a local Windows DPAPI protected ECDSA P-256 installation identity paired with an embedded RSA 2048 public key (zero private secrets in the app) to verify signed `CR1M-LEASE-V1` session proofs.
* **Unlimited PC Switches & Match Safe Leases:** 1 active Windows PC session at a time (unlimited lifetime PC switches; first move is instant, subsequent switches wait 24 hours). Active matches use a 360 second local lease with 120 second keep alive heartbeats and up to 15 minutes of HTTP `5xx` server outage grace so brief ISP hiccups never drop FPS mid match.
* **Seamless Legacy Migration:** Existing `v2.6` / `v2.7` buyers upgrading to `v2.8` migrate silently from their saved `CR1M-V2` receipt across all 4 slots with zero popups or retyping.
* **Safe Test Drive Protection:** Checks game signatures strictly read only before touching memory or starting your trial timer, so an unsupported game update consumes `0` trial minutes.
* **One Key Signed Updates (`U` + `ENTER`):** Checks for official releases silently in the background with zero startup delay. When you confirm an update, it verifies the RSA 2048 signature, PE64 header, and Windows CNG `SHA-256` hash before swapping the executable atomically (no batch or PowerShell scripts).

---

## Getting Started & Controls

### Quick Setup

1. **Download:** Get the official `CR1M Pro.zip` from **[https://cr1m.net](https://cr1m.net)** and extract all files into any normal folder (do not run directly from inside a ZIP preview window).
2. **Launch:** Double click `CR1M Pro.exe` to open the native desktop companion window (zero console window flash).
   * *Note:* If Windows SmartScreen appears on first launch of an unsigned executable, click **More info** then **Run anyway**.
3. **Start Playing:**
   * Click **Start Free Test Drive** for your **15 minute Free Test Drive**, or
   * Paste your `CR1M-XXXX-XXXX-XXXX` license key into the inline bar and click **Unlock** (keys at **[https://cr1m.net/buy](https://cr1m.net/buy)**; portable `license.key` next to `CR1M Pro.exe` is also supported).
4. **Save Your Preferred Client & Use System Tray:**
   * Click the star (`★`) on **MS Store**, **Steam**, or **WGC** to save your default edition.
   * Click any edition card body to launch or switch directly without changing your saved preferred default.
   * Close the window to keep CR1M Pro quietly in your Windows system tray (`0%` idle CPU): single left click launches your preferred client in 1 click, double click opens the window, and right click opens the custom rounded tray menu.
5. **Optional Classic CMD Terminal Mode:** Open **Gear** -> **FPS & Pipeline** -> **Classic CMD terminal** (`Off` by default) to revert to the legacy terminal layout (press `[G]` inside terminal mode or pass `--gui` anytime to switch back).

### Command Line Flags & Classic Console Shortcuts

| Flag / Shortcut | Action |
| :--- | :--- |
| `--gui` / `--cli` / `--noprompt` | Force Modern Desktop UI, Classic CMD terminal mode, or silent unattended CLI execution |
| `--start-minimized` / `--quick-launch` | Start directly in the Windows system tray, or trigger immediate 1 click preferred launch |
| `--no-ota` / `--version` | Skip background update check, or print version (`CR1M Pro Mod v2.8.1`) |
| `U` + `ENTER` *(Classic CMD)* | Download and install a verified official update in place when available |
| `R` / `F` / `O` / `G` *(Classic CMD)* | Clean relaunch (`R`), AMD DX11 Flip toggle (`F`), GPU control panel (`O`), or switch back to Modern Desktop UI (`G`) |

### Optional `config.txt` Settings

Place `config.txt` next to `CR1M Pro.exe` (or inside `%APPDATA%\CR1M_Pro_Mod\`) to customize defaults:

| Option | Values | What It Controls |
| :--- | :--- | :--- |
| `TargetFPS` | `AUTO` (default) or `30`..`225` | Automatically matches your monitor's smooth VRR safe ceiling (`<= 225 FPS`) or sets a lower custom cap |
| `Store` | `AUTO`, `MSSTORE`, `STEAM`, `WGC` | Chooses which Blitz edition to target automatically |
| `AutoEnableVRR` | `ASK` (default), `YES`, `NO` | Controls whether to prompt before enabling Windows VRR optimizations on VRR panels |
| `Language` | `AUTO` (default), `EN`, `RU`, `FR`, `TR`, `AR`, `PL` | Interface and console language (auto detects region with English default on active VPN) |
| `DisplayPipeline` | `AUTO` (default), `FLIP`, `OS_UPGRADE` | DirectX 11 presentation mode (`AUTO` picks the ideal path for your GPU and Windows build) |
| `PacerMode` | `AUTO` (default), `HYBRID`, `SPIN` | Frame pacing mode (`AUTO` uses the low CPU hybrid timer + spin tail pacer) |
| `Theme` | `AUTO` (default), `DARK`, `LIGHT` | Companion appearance (`AUTO` follows Windows Dark/Light mode automatically) |
| `TrayLeftClick` | `LAUNCH` (default), `OPEN` | System tray single left click action (`LAUNCH` starts preferred edition in 1 click) |
| `MinimizeOnClose` | `YES` (default), `NO` | Keep CR1M Pro in the system tray when closing the window |
| `ClassicConsole` | `NO` (default), `YES` | Revert to the legacy CMD terminal layout (also configurable under Gear -> FPS & Pipeline) |

---

## Release History

Click any version link to view full release notes, verification summaries, and official `SHA-256` checksums.

### Latest: [`v2.8.1`](https://github.com/HashemGitHuubMaxxing/CR1M-Pro/releases/tag/v2.8.1) (December 31, 2026)

* **Hardware Free Online Seat Licensing (DPAPI + ECDSA P-256 DPoP):** Replaced hardware bound paid licensing with hardware free Windows DPAPI + ECDSA P-256 online seat leasing (`/api/session/*`), RSA 2048 signed `CR1M-LEASE-V1` proofs, silent migration from legacy `CR1M-V2` receipts, 24 hour PC switch cooldown, and 360 second match safe leases with 15 minute HTTP `5xx` outage grace.
* **Resizable Native Window & In App Support / Policy Center:** Upgraded the companion window to a native resizable borderless Win32 window (`WS_THICKFRAME | WS_MAXIMIZEBOX`, Snap Layouts, Maximize/Restore, saved geometry) and added a native scrollable **Support & Policies** view (`support@cr1m.net`, Terms, Privacy, Refund, Disclaimer).
* **High FPS VRR Ceiling (`<= 225 FPS`) & Multi Monitor Refresh Guard:** Expanded the smooth VRR safe ceiling up to `225 FPS` on `240+ Hz` displays with `BattleCamera::UpdateRotation` quantization fixes and live monitor refresh tracking.

### Previous Releases

* **[`v2.7.0`](https://github.com/HashemGitHuubMaxxing/CR1M-Pro/releases/tag/v2.7.0) (December 25, 2026):**
  * **Native Rust Direct2D Companion UI:** Introduced a calm, standalone desktop companion built in pure Rust (`windows` Direct2D / DirectWrite, zero webviews or external DLLs) statically linked with the C++20 engine core into one single `CR1M Pro.exe`, featuring automatic Dark (Noir Liquid Chrome) & Light (Liquid Pearl Chrome) themes.
  * **System Tray & 1 Click Preferred Launch:** Star your preferred Blitz edition (`MS Store`, `Steam`, or `WGC`) once and launch immediately from the Windows system tray icon (`C1` crest with live emerald active indicator), complete with a custom rounded right click tray menu, non activating corner toasts, and instant switching to other installed editions without changing your saved default.
  * **Gear Settings Popover & Opt In Startup:** Configure Appearance, Language, Tray Left Click, Minimize on Close, strictly opt in Start with Windows (user visible Startup Folder `.lnk`, `Off` by default), Target FPS, DX11 Pipeline, Pacer Mode, Auto VRR, and a hidden **Classic CMD terminal** toggle inside Advanced (`Off` by default; `[G]` returns to Modern UI).

* **[`v2.6.2`](https://github.com/HashemGitHuubMaxxing/CR1M-Pro/releases/tag/v2.6.2) (December 24, 2026):**
  * **Zero Patch Safety Check Before Trial Starts:** Verifies core FPS and Frame Pacer game signatures completely read only before writing a single byte to Blitz or starting your Free Test Drive clock. If a game update breaks compatibility, `0` bytes are modified and `0` trial minutes are used.
  * **Stronger Free Test Drive Integrity:** Blocks spoofed or unreadable firmware environments from abusing Test Drive while keeping all existing licensed customers 100% unaffected.
  * **Instant Update Prompt on Outdated Builds:** Automatically offers one key `U` + `ENTER` verified self update whenever the server reports a required update (`HTTP 426`), and updates purchase links to `https://cr1m.net/buy`.

* **[`v2.6.1`](https://github.com/HashemGitHuubMaxxing/CR1M-Pro/releases/tag/v2.6.1) (December 16, 2026):**
  * **GPU Independent Licensing (HWID V3):** Switching GPUs on hybrid laptops or upgrading graphics cards no longer triggers license lockouts; existing `v2.6.0` keys migrate automatically.
  * **Crash Proof Lock Free Revert (`CM70`):** Upgraded to a safer 2 page W^X pacer that cleanly drops Blitz back to stock `60 FPS` on trial end or close with zero crashes, plus `[R]` clean vanilla restart.
  * **4 Slot Self Healing Backups & Cleaner Key Paste:** Automatically mirrors your offline license across 4 locations and cleans up accidental spaces or formatting when pasting keys.
* **[`v2.6.0`](https://github.com/HashemGitHuubMaxxing/CR1M-Pro/releases/tag/v2.6.0) (December 14, 2026):**
  * **100% Plain, Reproducible Public Releases:** Removed all encryption and packing; official `CR1M Pro.exe` builds are now compiled directly from this repo with modern PE hardening (`CFG`, `ASLR`, `DEP`) and public GitHub Actions `SHA-256` verification (`0 / 69` on VirusTotal).
  * **Strict W^X Frame Pacer (`CM66`):** Split frame pacer memory into separate Read/Write and Execute/Read pages, removing all `RWX` memory transitions across the entire app.
  * **Minimal Clean Footprint:** Moved Free Test Drive to lightweight server sync + one visible `trial.state` file, removing all `CLSID` keys, hidden files, and disk serial probes.
* **[`v2.5.0`](https://github.com/HashemGitHuubMaxxing/CR1M-Pro/releases/tag/v2.5.0) (December 10, 2026):**
  * **Hybrid Frame Pacer (`CRM6.5`):** Replaced pure CPU spin waiting with a high resolution WaitableTimer + spin tail pacer for cooler CPU temps, smoother DWM behavior, and zero post hitch frame bursts.
  * **NVIDIA Zero Touch & AMD Win11 Self Healing:** Dedicated DirectX 11 pipeline routing per GPU vendor, unified `[R]` relaunch across all 3 stores, AMD Win11 `[F]` toggle, and `libcef.dll` safe thread priority boosting with `1 Hz` Priority Guard.
* **[`v2.4.0`](https://github.com/HashemGitHuubMaxxing/CR1M-Pro/releases/tag/v2.4.0) (November 25, 2026):**
  * **3 Tier Update Resilient Engine:** Added structural fallbacks and signed remote signature hotfix support so Blitz patches keep working smoothly across game updates (full Blitz `11.22` support across MS Store, Steam, and WGC).
  * **Signed OTA Self Updater & Hardware EDID VRR Check:** Added zero latency background update checks, primary monitor EDID VRR capability detection, GPU control panel shortcuts (`[O]`), and interactive client switching (`M` / `S` / `W`).
* **`v2.3` (Initial Public Source Mirror):**
  * Published the modular C++20 source transparency repository featuring user mode QPC frame pacing (`<= 154 FPS`), 1:1 mouse aim, spotting hitch fixes, VRR preflight, and RSA 2048 offline receipt verification.

---

## Privacy, Network & Antivirus Transparency

### Exact Network Connections

CR1M Pro Mod communicates with **only one HTTPS host (`https://cr1m.net`)**. There is zero analytics, zero crash telemetry, zero third party tracking, and zero personal file or game account uploads.

| Endpoint | When It Runs | Purpose & Data Sent |
| :--- | :--- | :--- |
| `POST /api/session/check` | Startup / activation for paid keys | Verifies license key and binds/checks the hardware free ECDSA P-256 `installId` (`src/auth/license.cpp`) |
| `POST /api/session/start`, `/heartbeat`, `/end` | Active Blitz sessions for paid keys | Acquires and refreshes RSA 2048 signed 360s play leases every 120s (`src/auth/trial_watchdog.cpp`) |
| `POST /api/trial/start` & `/api/trial/sync` | Free Test Drive only (never called for paid keys) | Tracks remaining 15 minute Test Drive time using a one way `SHA-256` hardware hash (`src/auth/trial.cpp`) |
| `GET /api/geo` | Startup when Language is `AUTO` and no VPN is active | Lightweight country lookup for initial UI language selection (`src/core/app_controller.cpp`) |
| `GET /api/client/release` | Startup background check (skip with `--no-ota`) | Checks for a newer signed release; downloads `/releases/*.exe` only when you confirm an update |
| `GET /api/client/sigs` | Only if a Blitz update breaks a local signature | Fetches RSA 2048 signed signature hotfix rules |

### Local Files & Windows Registry Footprint

Zero hidden startup persistence, zero hidden files, zero `CLSID` keys, and zero background services. Startup on Windows sign in is strictly opt in (`Off` by default) and creates only a standard visible `.lnk` shortcut in the user's Startup folder when enabled by the user.

| Location | Purpose |
| :--- | :--- |
| `%APPDATA%\CR1M_Pro_Mod\` | Stores `license.key` (`CR1M-KEY-V3`), DPAPI sealed `install.id`, `ui_prefs.cfg`, `language.cfg`, `trial.state`, and cached signed hotfix rules |
| `%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\CR1M Pro.lnk` | Created **only** if you explicitly enable **Start with Windows** in Gear Settings (removed immediately when turned off) |
| `%LOCALAPPDATA%\CR1M_Pro_Mod\` & `%PROGRAMDATA%\CR1M_Pro_Mod\` | Redundant self healing backups of `license.key` and DPAPI sealed `install.id` |
| `HKCU\Software\CR1MPro` | Redundant backups (`LicenseReceipt`, `InstallIdentity`), local trial state, and signed revocation tombstones |
| `HKCU\Software\Microsoft\DirectX\UserGpuPreferences` | Sets `GpuPreference=2` and `VRROptimizeEnable=1` (`SwapEffectUpgradeEnable` is written **only** on AMD + Windows 11 22H2+; never touched on NVIDIA; MPO / `OverlayTestMode` is never touched) |
| `HKCU\System\GameConfigStore` | Disables Windows GameDVR capture overhead |
| `HKLM\SYSTEM\CurrentControlSet\Enum\DISPLAY\...\EDID` | **Read only** lookup of primary monitor VRR hardware specs |
| Folder containing `CR1M Pro.exe` | During user confirmed OTA updates, temporarily stages `.new` and renames the prior file to `.old` (automatically deleted on next launch) |

### Why Antivirus Tools Sometimes Inspect Game Optimizers

Because CR1M Pro Mod is an external native optimizer for `wotblitz.exe`, it uses standard Windows APIs that antivirus heuristics routinely inspect:

* **Process & Memory APIs (`OpenProcess`, `NtSuspendProcess`, `VirtualAllocEx`, `WriteProcessMemory`):** Used strictly to pause `wotblitz.exe` for roughly `1 ms`, apply verified engine fixes, and allocate the strict 2 page W^X (`PAGE_READWRITE` + `PAGE_EXECUTE_READ`, zero `RWX`) frame pacer cave.
* **Firmware Table Read (`GetSystemFirmwareTable('RSMB')`):** Read only SMBIOS lookup used strictly for the optional 15 minute Free Test Drive anti abuse check (never called for paid licenses).
* **In Place Updater (`WinHttpReadData`, `MoveFileExW`, `CreateProcessW`):** Used strictly when you press `U` + `ENTER` to install an RSA 2048 and Windows CNG `SHA-256` verified update from `https://cr1m.net` (zero `cmd.exe`, `powershell.exe`, or batch scripts).

> **EULA Notice:** CR1M Pro Mod is strictly focused on performance, frame pacing, and bug fixes with zero cheat functionality. However, modifying game memory at runtime may conflict with Wargaming's EULA. Use at your own discretion.

---

## Verify Official Builds Yourself

Every official release is built from a tagged commit in this repository using pinned `llvm-mingw-20261117-ucrt-x86_64` (Clang 23.1.6) + pinned Rust `1.100.1` (`x86_64-pc-windows-gnullvm`; MSVC x64 is also supported).

### Option 1: Check Public GitHub Actions Logs

Every release tag automatically runs [`.github/workflows/verify-release-build.yml`](.github/workflows/verify-release-build.yml) on Microsoft hosted `windows-latest` runners. It builds `CR1M Pro.exe` and `CR1M Pro.zip` twice to prove bit for bit reproducibility, audits PE security hygiene, and prints the exact `SHA-256` hashes publicly without hosting any executables.

### Option 2: Compile Locally on Windows (Personal Audit)

Under License Section 1(b), you can reproduce the official `SHA-256` checksum on your own PC:

```powershell
winget install --id MartinStorsjo.LLVM-MinGW.UCRT --version 20261117 --exact
powershell -NoProfile -ExecutionPolicy Bypass -File .\build_release.ps1
```

Then compare the output `SHA-256` against your downloaded file using `Get-FileHash "CR1M Pro.exe"`.

---

## Repository Layout

```text
ui/src/
  main.rs            # Pure GUI entry point, CLI routing, single instance handoff
  main_window.rs     # Resizable Direct2D companion renderer, hit testing & Win32 message loop
  d2d.rs             # Direct2D / DirectWrite / WIC resource manager & vector icon primitives
  theme.rs           # Noir Liquid Chrome (Dark) & Liquid Pearl Chrome (Light) design tokens
  layout.rs          # Deterministic DIP layout geometry & multi monitor popup clamping
  strings.rs         # Complete 6 language (EN/RU/FR/TR/AR/PL) localized UI string catalog
  legal_docs.rs      # Embedded synchronized Support & Policies legal documents
  text_input.rs      # Custom Direct2D inline license key input with clipboard & selection
  tray.rs            # Windows NOTIFYICON_VERSION_4 system tray icon & click disambiguator
  tray_menu.rs       # Custom rounded Direct2D right click tray menu
  toast.rs           # Non activating layered Direct2D corner notifications
  ffi.rs             # Typed serde snapshot & safe extern "C" engine bridge
  bin/visual_capture.rs # Headless 2x WIC Direct2D visual verification harness

include/cr1m/
  build_config.hpp   # Toolchain, C++20, and compile time configuration guards
  c_api.h            # Plain C ABI between Rust frontend and C++20 engine core
  app_controller.hpp # Non blocking STA worker engine & state snapshot serializer
  cli_runner.hpp     # Legacy Classic CMD terminal mode (--cli / --noprompt / Advanced toggle)
  auth_proof.hpp     # Move only authorization capability token
  install_identity.hpp # Hardware free Windows DPAPI + ECDSA P-256 DPoP identity
  win_runtime.hpp    # Win32 / NT process & memory helpers
  util.hpp           # UTF8/UTF16, JSON, atomic file I/O, hex & constant time helpers
  i18n.hpp           # Auto detected 6 language localization
  config.hpp         # ui_prefs.cfg & config.txt persistence + opt in Startup .lnk helper
  hwid.hpp           # Silicon fingerprint (CPUID/SMBIOS/DXGI) & spoofer audit (Trial only)
  auth.hpp           # Online DPoP seat session client, RSA 2048 lease verify & signed OTA updater
  trial.hpp          # 15 minute Free Test Drive & Paid Online Lease watchdogs
  vrr.hpp            # Primary EDID VRR parser, GPU topology, DXGI/ADLX/NVAPI & GPU apps
  clients.hpp        # MS Store (x64), Steam (x86), and WGC (x86) discovery/launch
  aob.hpp            # Single read AOB scanner, PE/IAT structural & manifest rule parsers
  pacer.hpp          # CRM6.5 / CM70 Hybrid WaitableTimer + PAUSE x64/x86 cave emitters
  patcher.hpp        # System priority tweaks, safe revert, and x64/x86 engine patchers

src/
  core/              # app_controller.cpp, c_api.cpp, cli_runner.cpp, win_runtime.cpp, util.cpp, i18n.cpp, config.cpp
  auth/              # install_identity.cpp, hwid.cpp, license.cpp, trial.cpp, trial_watchdog.cpp
  platform/          # vrr.cpp, clients.cpp
  engine/            # aob.cpp, pacer.cpp, patcher_x64.cpp, patcher_x86.cpp
```

---

## License & Support

* **License:** Governed by the **[CR1M Source Available License v1.0](LICENSE)**. You may inspect, audit, and compile this source code strictly for personal noncommercial use on your own PC. **Redistributing compiled binaries, modified builds, or forks (free or paid) is strictly prohibited.**
* **Read Only Source Mirror:** This repository is maintained as a public transparency mirror and does not accept unsolicited pull requests.
* **Support & Security:** For help, license questions, bug reports, or private security disclosures, contact **[support@cr1m.net](mailto:support@cr1m.net)** (see [SECURITY.md](SECURITY.md)).
