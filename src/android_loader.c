/* src/android_loader.c (Extended Phase 4)
 * Sets up UID, groups, seccomp, and execs the real app_process64.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <syslog.h>
#include <grp.h>
#include <sys/prctl.h>
#include "android_loader.h"
#include "riza-uidmgr.h"

#define APP_PROCESS_PATH "/system/bin/app_process64"

pid_t launch_android_app(const android_app_desc_t *desc) {
    pid_t pid = fork();
    if (pid == 0) {
        /* ===== CHILD ===== */
        /* 1. Network/PID/Mount isolation (Setup in Phase 3) */
        
        /* 2. UID/GID Assignment */
        int app_uid = riza_alloc_uid(desc->pkg_name);
        gid_t groups[] = { app_uid, 3003, 3004 }; /* AID_INET, AID_NET_RAW */
        setgroups(3, groups);
        setresgid(app_uid, app_uid, app_uid);
        setresuid(app_uid, app_uid, app_uid);
        
        /* 3. Seccomp Sandbox */
        if (riza_uidmgr_setup_seccomp() != 0) _exit(1);
        
        /* 4. Env Setup */
        setenv("LD_PRELOAD", "/usr/lib/libbionic_shim.so", 1);
        setenv("ANDROID_BINDER_FD", "10", 0); /* Fallback hint */
        setenv("ANDROID_DATA", "/android/data", 1);
        setenv("ANDROID_ROOT", "/android/system", 1);
        
        char *const art_argv[] = {
            APP_PROCESS_PATH,
            "/android/system",
            "com.android.internal.os.RuntimeInit",
            "--application",
            "--nice-name",
            (char*)desc->pkg_name,
            NULL
        };
        
        printf("[LOADER] Executing real ART app_process64 for %s (UID: %d)\n", desc->pkg_name, app_uid);
        execv(APP_PROCESS_PATH, art_argv);
        perror("[LOADER] execv failed. Did you run 'make aosp-pull'?");
        _exit(1);
    }
    return pid;
}
