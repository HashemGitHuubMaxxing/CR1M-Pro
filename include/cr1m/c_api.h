// Copyright (c) 2026 CR1M (https://cr1m.net | support@cr1m.net)
// Licensed under CR1M Source Available License v1.0 (see LICENSE).
// Redistribution of compiled binaries or modified forks is strictly prohibited.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Cr1mEngine Cr1mEngine;

int         cr1m_should_launch_classic_console(void);
int         cr1m_run_legacy_cli(int argc, char** argv);
void        cr1m_relaunch_self_with_args(const char* utf8Args, int withConsole);
const char* cr1m_mod_version(void);

Cr1mEngine* cr1m_engine_create(void* notifyHwnd,
                               uint32_t stateMsg,
                               uint32_t otaExitMsg,
                               uint32_t relaunchCmdMsg,
                               const char* startupJsonUtf8);
void        cr1m_engine_destroy(Cr1mEngine* eng);
void        cr1m_engine_emergency_revert(Cr1mEngine* eng);

char*       cr1m_engine_get_snapshot_json(Cr1mEngine* eng);
void        cr1m_free_string(char* ptr);

void        cr1m_engine_set_window_visible(Cr1mEngine* eng, int visible);
void        cr1m_engine_activate_preferred(Cr1mEngine* eng, int fromTrayClick);
void        cr1m_engine_launch_client(Cr1mEngine* eng, const char* storeUtf8, int forceRelaunch);
void        cr1m_engine_set_preferred_client(Cr1mEngine* eng, const char* storeUtf8);
void        cr1m_engine_submit_license_key(Cr1mEngine* eng, const char* rawKeyUtf8, int confirmSpoofer);
void        cr1m_engine_update_prefs_json(Cr1mEngine* eng, const char* prefsJsonUtf8);
void        cr1m_engine_apply_vrr_fix(Cr1mEngine* eng);
void        cr1m_engine_open_gpu_app(Cr1mEngine* eng);
void        cr1m_engine_check_updates(Cr1mEngine* eng);
void        cr1m_engine_install_ota(Cr1mEngine* eng);
void        cr1m_engine_relaunch_vanilla(Cr1mEngine* eng);
void        cr1m_engine_relaunch_classic_cmd(Cr1mEngine* eng);
void        cr1m_engine_cancel_launch(Cr1mEngine* eng);
void        cr1m_engine_dismiss_banner(Cr1mEngine* eng);
void        cr1m_engine_refresh(Cr1mEngine* eng);

#ifdef __cplusplus
}
#endif
