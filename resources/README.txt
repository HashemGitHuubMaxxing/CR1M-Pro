================================================================================
                                CR1M Pro Mod
  This modification is delivered by CR1M, and I hope you enjoy your experience.
================================================================================

1. WHAT IS INCLUDED
-------------------
- Modern Desktop Companion & System Tray:
  * Calm, lightweight native Direct2D companion app with Dark & Light themes
    that match Windows automatically, plus a resizable native Windows window
    and built in Support & Policies center.
  * Star your preferred Blitz edition (MS Store, Steam, or WGC) once, then
    click CR1M Pro in the Windows system tray for 1 click activation.
  * Launch or switch to any other installed Blitz edition directly from the
    window or right click tray menu without changing your saved default.
  * Optional hidden toggle inside Gear -> FPS & Pipeline -> Classic CMD
    terminal to revert to the legacy console layout (press [G] in console
    mode or pass --gui anytime to return to the modern desktop UI).
- Universal Client Support: Works seamlessly with 64 bit (Microsoft Store /
  Xbox App) and 32 bit (Steam & Wargaming Game Center) editions of World of
  Tanks Blitz from one single standalone executable.
- Update Resilient Architecture: Adapts cleanly across supported game updates,
  with signed hotfix fallback and clear status reporting per module.
- Precision Frame Pacing: Synchronizes frame delivery to your monitor refresh
  rate at a permanently enforced VRR safe ceiling (up to 225 FPS) with ultra
  low frame time variance.
- Live Windows VRR & GPU Quick Access: Checks whether Windows VRR is enabled,
  lets you enable it in one click, and opens your NVIDIA, AMD, or Intel GPU
  control panel directly from the app.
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
1. Extract CR1M Pro.exe (and optional config.txt) into a normal folder of your
   choice (do not run directly from inside a ZIP preview window).
2. Double click CR1M Pro.exe.
   (Note: If Windows SmartScreen appears on first launch of an unsigned build,
   click "More info" -> "Run anyway".)
3. Click Start Free Test Drive to begin your 15 minute Free Test Drive
   immediately, OR paste your personal CR1M-XXXX-XXXX-XXXX license key into
   the inline bar and click Unlock (keys available at https://cr1m.net/buy).
4. On first activation, CR1M Pro validates your key over HTTPS using a
   hardware free Windows DPAPI + ECDSA P-256 install identity and saves your
   key locally to %APPDATA%\CR1M_Pro_Mod\license.key.
   (Optional: you can also paste your CR1M-XXXX-XXXX-XXXX key into a file named
   license.key right next to CR1M Pro.exe to activate automatically on launch.)
5. You can paste your CR1M-XXXX-XXXX-XXXX key live mid game during your
   15 minute Free Test Drive (or after it ends) using this exact same
   CR1M Pro.exe (no separate download is needed). If your Test Drive ends mid
   match, Blitz stays safely playable at stock 60 FPS without crashing.
6. Paid licenses use a single PC online seat: active play requires an internet
   connection (matching WoT Blitz), with an automatic 6 minute grace buffer for
   brief ISP hiccups. Moving your key to a new Windows PC is unlimited: your
   first move is instant, and subsequent PC moves require a 24 hour cooldown.
   (When online, CR1M Pro also checks for signed updates; pass --no-ota to skip.)

3. DAILY LAUNCH & SYSTEM TRAY WORKFLOW
--------------------------------------
1. Click the star on Microsoft Store, Steam, or WGC inside the CR1M Pro window
   to save your preferred edition.
2. Close the window to keep CR1M Pro quietly in your Windows system tray
   (zero idle CPU).
3. Left click the CR1M tray emblem once to launch and optimize your preferred
   Blitz edition immediately. Double click the tray emblem to open the window,
   or right click for instant client switching, Clean Relaunch, Updates, or Quit.
4. Optional Startup: You can opt in to Start with Windows inside Gear Settings
   (OFF by default; creates a visible shortcut in your user Startup folder).

4. OPTIONAL CONFIGURATION (config.txt) & CLI FLAGS
--------------------------------------------------
Settings saved in the Gear popover persist in %APPDATA%\CR1M_Pro_Mod\ui_prefs.cfg
and mirror to config.txt next to CR1M Pro.exe:
  TargetFPS=AUTO        # AUTO (smooth VRR ceiling <=225 FPS) or 30..225
  Store=AUTO            # AUTO, MSSTORE, STEAM, or WGC
  AutoEnableVRR=ASK     # ASK, YES, or NO
  Language=AUTO         # AUTO, EN, RU, FR, TR, AR, or PL
  DisplayPipeline=AUTO  # AUTO (recommended), FLIP, or OS_UPGRADE
  PacerMode=AUTO        # AUTO (recommended), HYBRID, or SPIN
  Theme=AUTO            # AUTO, DARK, or LIGHT
  TrayLeftClick=LAUNCH  # LAUNCH or OPEN
  MinimizeOnClose=YES   # YES or NO
  ClassicConsole=NO     # NO (modern desktop UI) or YES (classic CMD terminal)

CLI flags: --gui, --cli, --noprompt, --start-minimized, --quick-launch,
--no-ota, --store=MSSTORE|STEAM|WGC, --lang=EN|RU|FR|TR|AR|PL, --version.

5. UPDATES, SUPPORT & LICENSE RECOVERY
--------------------------------------
Check for the latest release, recover a lost license key, or get setup help
anytime at https://cr1m.net/buy or contact support@cr1m.net.

================================================================================
                        CR1M Pro Mod v2.8.1 | Delivered by CR1M
================================================================================
