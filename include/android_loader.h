/* include/android_loader.h
 * ===========================================================================
 * RIZA OS – ANDROID RUNTIME LOADER (ART Integration Shim)
 * This header is the bridge between "we have Android" and "we ARE Android."
 * ===========================================================================
 */

#ifndef _RIZA_ANDROID_LOADER_H
#define _RIZA_ANDROID_LOADER_H

#include <sys/types.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Return codes
 * ------------------------------------------------------------------------- */
#define AL_OK              0
#define AL_ERR_NAMESPACE  -1   /* Failed to create namespaces */
#define AL_ERR_MOUNT      -2   /* Failed to bind-mount app files */
#define AL_ERR_FORK       -3   /* fork() failed */
#define AL_ERR_EXEC       -4   /* execv() or dlopen() failed */
#define AL_ERR_TIMEOUT    -5   /* App failed to start within deadline */
#define AL_ERR_ARGS       -6   /* Bad arguments */

/* ---------------------------------------------------------------------------
 * App descriptor – filled before launch, read by child
 * ------------------------------------------------------------------------- */
typedef struct android_app_desc {
    char pkg_name[256];          /* e.g. "com.example.myapp"             */
    char entry_activity[512];    /* e.g. ".MainActivity"                  */
    char apk_path[512];          /* e.g. "/android/data/app/com.example.myapp.apk" */
    char data_dir[512];          /* e.g. "/android/data/data/com.example.myapp" */
    int  uid;                    /* App UID (fake for Phase 3; real for Phase 4) */
    int  flags;                  /* Reserved */
} android_app_desc_t;

/* ---------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */

/**
 * launch_android_app – Fork an isolated process and run an Android app.
 *
 * Creates a new mount namespace, bind-mounts the app's APK directory into
 * a chroot-like /data/app/<pkg> tree, sets LD_PRELOAD to our Bionic shim,
 * then exec()s app_process64 (or the stub if ART is absent).
 *
 * Returns the child PID on success, or negative AL_ERR_* on failure.
 */
pid_t launch_android_app(const android_app_desc_t *desc);

/**
 * wait_android_app – Wait for app process to exit.
 *
 * Returns the app's exit code (0 = clean, non-zero = crash/error).
 * Logs crash information to syslog.
 */
int wait_android_app(pid_t pid);

/**
 * android_loader_property_get – Proxy property_get to the Riza broker.
 * Falls back to the Bionic shim's local /run/riza/properties/ store.
 */
int android_loader_property_get(const char *key, char *value,
                                const char *default_value);

/**
 * android_loader_property_set – Proxy property_set to the Riza broker.
 */
int android_loader_property_set(const char *key, const char *value);

/**
 * android_loader_init – Must be called once before any launch.
 * Verifies toolchain, creates required directory tree.
 *
 * Returns 0 on success, -1 on fatal error.
 */
int android_loader_init(void);

#ifdef __cplusplus
}
#endif

#endif /* _RIZA_ANDROID_LOADER_H */
