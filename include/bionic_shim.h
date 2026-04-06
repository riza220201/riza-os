/* include/bionic_shim.h (Extended Phase 4) */
#ifndef _RIZA_BIONIC_SHIM_H
#define _RIZA_BIONIC_SHIM_H

#include <sys/cdefs.h>
#include <stdarg.h>
#include <stdint.h>
#include <pthread.h>

__BEGIN_DECLS

int __android_log_print(int prio, const char *tag, const char *fmt, ...);
int property_get(const char *key, char *value, const char *default_value);
int property_set(const char *key, const char *value);

int __system_property_get(const char *name, char *value);
int __system_property_set(const char *name, const char *value);

int ashmem_create_region(const char *name, size_t size);
int ashmem_pin_region(int fd, size_t offset, size_t len);
int ashmem_unpin_region(int fd, size_t offset, size_t len);

void* android_dlopen_ext(const char* filename, int flags, const void* extinfo);

__END_DECLS
#endif
