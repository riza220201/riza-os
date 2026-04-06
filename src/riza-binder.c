/* src/riza-binder.c
 * Wrapper for /dev/binderfs/binder ioctls.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <errno.h>
#include "riza-binder.h"

int riza_binder_open(const char *driver) {
    int fd = open(driver, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        perror("[BINDER] open");
        return -1;
    }
    
    int vers = 0;
    if (ioctl(fd, BINDER_VERSION, &vers) < 0 || vers != BINDER_CURRENT_PROTOCOL_VERSION) {
        fprintf(stderr, "[BINDER] Version mismatch or ioctl failed\n");
        close(fd);
        return -1;
    }
    
    /* mmap 1MB for transactions */
    void *map = mmap(NULL, 1024 * 1024, PROT_READ, MAP_PRIVATE, fd, 0);
    if (map == MAP_FAILED) {
        perror("[BINDER] mmap");
        close(fd);
        return -1;
    }
    return fd;
}

int riza_binder_become_context_manager(int fd) {
    int dummy = 0;
    if (ioctl(fd, BINDER_SET_CONTEXT_MGR, &dummy) < 0) {
        perror("[BINDER] BINDER_SET_CONTEXT_MGR");
        return -1;
    }
    return 0;
}

int riza_binder_write_read(int fd, struct binder_write_read *bwr) {
    if (ioctl(fd, BINDER_WRITE_READ, bwr) < 0) {
        perror("[BINDER] BINDER_WRITE_READ");
        return -1;
    }
    return 0;
}
