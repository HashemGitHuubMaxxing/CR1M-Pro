#![windows_subsystem = "windows"]

use cr1m_ui::ffi::{
    StartupOptionsJson, mod_version, relaunch_self_with_args, run_legacy_cli,
    should_launch_classic_console,
};
use cr1m_ui::main_window::live::{WAKE_MSG_NAME, run_gui_app};
use std::io::Write;
use windows::Win32::Foundation::{
    CloseHandle, ERROR_ALREADY_EXISTS, GetLastError, HANDLE, LPARAM, WPARAM,
};
use windows::Win32::System::Com::{
    COINIT_APARTMENTTHREADED, COINIT_DISABLE_OLE1DDE, CoInitializeEx, CoUninitialize,
};
use windows::Win32::System::Console::{ATTACH_PARENT_PROCESS, AttachConsole};
use windows::Win32::System::Threading::CreateMutexW;
use windows::Win32::UI::HiDpi::{
    DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, SetProcessDpiAwarenessContext,
};
use windows::Win32::UI::WindowsAndMessaging::{
    AllowSetForegroundWindow, FindWindowW, GetWindowThreadProcessId, PostMessageW,
    RegisterWindowMessageW,
};
use windows::core::w;

fn main() {
    let args: Vec<String> = std::env::args().collect();

    // Fast path: --version prints cleanly to parent console if attached and exits 0
    if args.iter().skip(1).any(|a| a.eq_ignore_ascii_case("--version")) {
        unsafe {
            let _ = AttachConsole(ATTACH_PARENT_PROCESS);
        }
        let ver = mod_version();
        let _ = writeln!(std::io::stdout(), "CR1M Pro Mod v{}", ver);
        let _ = std::io::stdout().flush();
        std::process::exit(0);
    }

    let mut force_cli = false;
    let mut force_gui = false;
    let mut ota_restart = false;
    let mut opts = StartupOptionsJson::default();

    for arg in args.iter().skip(1) {
        let lower = arg.to_ascii_lowercase();
        if lower == "--cli" || lower == "--noprompt" {
            force_cli = true;
        } else if lower == "--gui" {
            force_gui = true;
        } else if lower == "--no-ota" {
            opts.no_ota = true;
        } else if lower == "--reset-lang" {
            opts.reset_lang = true;
        } else if lower == "--start-minimized" {
            opts.start_minimized = true;
        } else if lower == "--quick-launch" {
            opts.quick_launch = true;
        } else if lower == "--ota-restart" {
            ota_restart = true;
        } else if lower == "--trial-ended" {
            opts.trial_just_ended = true;
        } else if let Some(v) = lower.strip_prefix("--trial-store=") {
            opts.trial_store_hint = v.to_ascii_uppercase();
        } else if let Some(v) = lower.strip_prefix("--store=") {
            opts.cli_store = v.to_ascii_uppercase();
        } else if let Some(v) = lower.strip_prefix("--lang=") {
            opts.cli_lang = v.to_ascii_uppercase();
        } else if let Some(v) = lower.strip_prefix("--pipeline=") {
            opts.cli_pipeline = v.to_ascii_uppercase();
        } else if let Some(v) = lower.strip_prefix("--pacer=") {
            opts.cli_pacer = v.to_ascii_uppercase();
        }
    }

    // Respect explicit --cli/--noprompt OR user's saved Advanced "Classic CMD terminal" preference (unless --gui was passed)
    if force_cli || (!force_gui && should_launch_classic_console()) {
        let code = run_legacy_cli(&args);
        std::process::exit(code);
    }

    unsafe {
        let _ = SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        let hr_com = CoInitializeEx(None, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        let com_ok = hr_com.is_ok();

        // Single-instance mutex (retry cleanly during --ota-restart while old EXE finishes exiting)
        let max_tries = if ota_restart { 20 } else { 1 };
        let mut mutex_handle: Option<HANDLE> = None;
        for attempt in 0..max_tries {
            if let Ok(h) = CreateMutexW(None, false, w!("Local\\CR1M_Pro_Companion_SingleInstance_v1")) {
                if GetLastError() == ERROR_ALREADY_EXISTS {
                    let _ = CloseHandle(h);
                    if attempt + 1 < max_tries {
                        std::thread::sleep(std::time::Duration::from_millis(120));
                        continue;
                    }
                    // Hand off cleanly to running instance
                    if let Ok(existing) = FindWindowW(w!("CR1M_Pro_MainWindow_v1"), None) {
                        if !existing.is_invalid() {
                            let mut pid: u32 = 0;
                            let _ = GetWindowThreadProcessId(existing, Some(&mut pid));
                            if pid != 0 {
                                let _ = AllowSetForegroundWindow(pid);
                            }
                            let wake_msg = RegisterWindowMessageW(WAKE_MSG_NAME);
                            if wake_msg != 0 {
                                let _ = PostMessageW(
                                    Some(existing),
                                    wake_msg,
                                    WPARAM(usize::from(opts.quick_launch)),
                                    LPARAM(0),
                                );
                            }
                        }
                    }
                    if com_ok {
                        CoUninitialize();
                    }
                    std::process::exit(0);
                } else {
                    mutex_handle = Some(h);
                    break;
                }
            }
        }

        let Some(mutex) = mutex_handle else {
            if com_ok {
                CoUninitialize();
            }
            std::process::exit(1);
        };

        let (code, relaunch_classic) = run_gui_app(opts, mutex);
        if com_ok {
            CoUninitialize();
        }
        if relaunch_classic {
            relaunch_self_with_args("--cli", true);
        }
        std::process::exit(code);
    }
}
