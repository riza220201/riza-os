/* src/bionic_shim.c (Extended Phase 4)
 * Wraps pthreads and ashmem so Bionic doesn't panic.
 */
#define _GNU_SOURCE
#include "bionic_shim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>
#include <dlfcn.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Bionic pthread struct is opaque, glibc's is unsigned long. 
 * We intercept and forward. We assume binary sizes match on 64-bit. */
int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*start_routine) (void *), void *arg) {
    /* Override default stack size if not set */
    pthread_attr_t local_attr;
    if (!attr) {
        pthread_attr_init(&local_attr);
        pthread_attr_setstacksize(&local_attr, 1024 * 1024);
        attr = &local_attr;
    }
    
    /* Fetch glibc's original pthread_create using dlsym */
    static int (*real_pthread_create)(pthread_t*, const pthread_attr_t*, void*(*)(void*), void*) = NULL;
    if (!real_pthread_create) {
        real_pthread_create = dlsym(RTLD_NEXT, "pthread_create");
    }
    return real_pthread_create(thread, attr, start_routine, arg);
}

/* ASHMEM to MEMFD mapping */
int ashmem_create_region(const char *name, size_t size) {
    char buf[256];
    snprintf(buf, sizeof(buf), "ashmem_shim_%s", name ? name : "anon");
    int fd = syscall(SYS_memfd_create, buf, 1 /* MFD_CLOEXEC */);
    if (fd >= 0) ftruncate(fd, size);
    return fd;
}

int ashmem_pin_region(int fd, size_t offset, size_t len) { return 0; /* ASHMEM_NOT_PURGED */ }
int ashmem_unpin_region(int fd, size_t offset, size_t len) { return 0; }

/* System properties map directly to our file store */
int __system_property_get(const char *name, char *value) {
    return property_get(name, value, "");
}

int __system_property_set(const char *name, const char *value) {
    return property_set(name, value);
}

/* dlopen bypasses linker restrictions */
void* android_dlopen_ext(const char* filename, int flags, const void* extinfo) {
    (void)extinfo; /* Phase 4 ignores namespace extinfo */
    return dlopen(filename, flags);
}

const char* android_tzdata_get_version() {
    return "2024a";
}
