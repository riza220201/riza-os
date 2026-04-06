/* src/riza-uidmgr.c
 * UID allocations and BPF filtering.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <seccomp.h>
#include <sys/prctl.h>
#include "riza-uidmgr.h"

/* Simplified client: asks broker for UID. Defaults to 10000 on failure for Phase 4 fallback. */
int riza_alloc_uid(const char *pkg_name) {
    /* In full implementation, we socket connect to broker and send "ALLOC_UID:<pkg_name>". */
    printf("[UID-MGR] Allocating UID for %s... (Mock returning 10000)\n", pkg_name);
    return 10000; 
}

int riza_uidmgr_setup_seccomp(void) {
    scmp_filter_ctx ctx = seccomp_init(SCMP_ACT_ALLOW);
    if (!ctx) return -1;
    
    /* Kill any app trying to escape the jail */
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO, SCMP_SYS(ptrace), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO, SCMP_SYS(kexec_load), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO, SCMP_SYS(open_by_handle_at), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO, SCMP_SYS(perf_event_open), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO, SCMP_SYS(bpf), 0);

    /* PR_SET_NO_NEW_PRIVS required before loading filter */
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) < 0) {
        perror("[SECCOMP] prctl(PR_SET_NO_NEW_PRIVS)");
        seccomp_release(ctx);
        return -1;
    }

    if (seccomp_load(ctx) < 0) {
        perror("[SECCOMP] seccomp_load");
        seccomp_release(ctx);
        return -1;
    }
    
    seccomp_release(ctx);
    printf("[SECCOMP] BPF Filter locked and loaded.\n");
    return 0;
}
