================================================================================
                                CR1M Pro Mod
  This modification is delivered by CR1M, and I hope you enjoy your experience.
================================================================================

1. WHAT IS INCLUDED
-------------------
- Universal Client Support: Works seamlessly with 64 bit (Microsoft Store /
  Xbox App) and 32 bit (Steam & Wargaming Game Center) editions of World of
  Tanks Blitz from one single executable.
- Update Resilient Architecture: Adapts cleanly across supported game updates,
  with signed hotfix fallback and clear status reporting per module.
- Precision Frame Pacing: Synchronizes frame delivery to your monitor refresh
  rate at a VRR safe ceiling (up to 154 FPS) with ultra low frame time variance.
- Preflight GPU & VRR Audit: Checks Windows VRR, DXGI Tearing, AMD FreeSync,
  and NVIDIA G-SYNC/VRR, prompting to enable recommended settings if turned off.
- Precision 1:1 Mouse Aim:
  * Delivers crisp, linear 1:1 mouse response across Arcade & Sniper views.
  * Eliminates high FPS aim sluggishness, input drag, and micro deadzones.
- Tank Spotting Smoothness:
  * Eliminates micro stutters and frame hitches when enemy tanks are spotted
    in battle.
- System Priority & GPU Sync: Configures Windows high performance GPU delivery,
  raises game priority, disables power throttling, and removes background drags.

2. FREE TEST DRIVE & FIRST TIME ACTIVATION
------------------------------------------
1. Extract CR1M Pro.exe (and optional config.txt) into a folder of your choice.
2. Double click CR1M Pro.exe.
   (Note: If Windows SmartScreen appears on first launch of an unsigned build,
   click "More info" -> "Run anyway".)
3. Press [ENTER] to start your 15 minute Free Test Drive immediately, OR paste
   your personal CR1M-XXXX-XXXX-XXXX license key from https://cr1m.net/test-drive.
4. On first activation, CR1M Pro connects briefly over HTTPS to bind your
   key to this PC and downloads a cryptographically signed RSA 2048 offline
   receipt to %APPDATA%\CR1M_Pro_Mod\license.key.
   (Optional: you can also paste your CR1M-XXXX-XXXX-XXXX key into a file named
   license.key right next to CR1M Pro.exe to activate automatically on launch.)
5. You can also paste your CR1M-XXXX-XXXX-XXXX key live mid game during your
   15 minute Free Test Drive (or after it ends) using this exact same
   CR1M Pro.exe (no separate download is needed). If your Test Drive ends mid
   match, Blitz stays safely playable at stock 60 FPS and you can press [R] in
   the restarted window anytime to relaunch Blitz cleanly in stock vanilla mode.
6. Every launch after first activation verifies your RSA 2048 receipt locally
   and works even when offline. (When online, CR1M Pro runs a quick read-only
   check for signed updates and license status; pass --no-ota to skip update
   checks.)

3. DAILY LAUNCH & MULTI CLIENT SELECTOR
---------------------------------------
1. Run CR1M Pro.exe (recommended: launch Blitz directly through CR1M Pro
   on Steam for best frame pacing, or attach while Blitz is open).
   Tip (Steam): If you attach while already in game and notice Alt Tab or flip
   stutter, press [R] when prompted to cleanly relaunch Steam through the mod.
2. If you have more than one edition installed (Microsoft Store, Steam, WGC),
   press M, S, or W and hit ENTER to choose which client to attach or launch.
3. CR1M Pro synchronizes with the initialized game engine, activates all
   optimizations, and confirms [SUCCESS]. If a new game update skips any module,
   the terminal displays a direct link to check for updates.

4. OPTIONAL CONFIGURATION (config.txt)
--------------------------------------
Place config.txt next to CR1M Pro.exe (or in %APPDATA%\CR1M_Pro_Mod\) to
override defaults:
  TargetFPS=AUTO        # AUTO (display synced <=154 FPS) or custom integer
  Store=AUTO            # AUTO (prompts if >1 installed), MSSTORE, STEAM, or WGC
  AutoEnableVRR=ASK     # ASK, YES, or NO
  Language=AUTO         # AUTO (detects PC language; asks EN/RU once on 1st run), EN, or RU
  DisplayPipeline=AUTO  # AUTO (recommended), FLIP, or OS_UPGRADE
  PacerMode=AUTO        # AUTO (recommended), HYBRID, or SPIN

5. UPDATES, SUPPORT & LICENSE RECOVERY
--------------------------------------
Check for the latest release, recover a lost license key, or get setup help
anytime at https://cr1m.net/test-drive or contact support@cr1m.net.

================================================================================
                        CR1M Pro Mod v2.6.1 | Delivered by CR1M
================================================================================
