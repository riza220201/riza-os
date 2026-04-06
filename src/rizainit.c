/* src/rizainit.c (Extended Phase 4)
 * Adds binderfs and selinux initialization.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <selinux/selinux.h>

void selinux_init(void) {
    printf("[PID 1] Loading SELinux policy...\n");
    if (selinux_mkload_policy(1) == 0) {
        printf("[PID 1] SELinux Enforcing.\n");
    } else {
        printf("[PID 1] WARNING: SELinux policy load failed.\n");
    }
}

void setup_filesystems(void) {
    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    mount("devtmpfs", "/dev", "devtmpfs", 0, "mode=0755");
    mount("tmpfs", "/run", "tmpfs", 0, "mode=0755");
    
    /* Phase 4: Mount binderfs */
    mkdir("/dev/binderfs", 0755);
    if (mount("binder", "/dev/binderfs", "binder", 0, NULL) == 0) {
        symlink("/dev/binderfs/binder", "/dev/binder");
        symlink("/dev/binderfs/hwbinder", "/dev/hwbinder");
        symlink("/dev/binderfs/vndbinder", "/dev/vndbinder");
    } else {
        perror("[PID 1] Failed to mount binderfs");
    }
}

int main(void) {
    setup_filesystems();
    selinux_init();
    
    /* Spawn service manager, which spawns the rest of the world */
    char *args[] = {"/sbin/rizasvcmgr", NULL};
    if (fork() == 0) execv("/sbin/rizasvcmgr", args);
    
    while (1) pause();
    return 0;
}
