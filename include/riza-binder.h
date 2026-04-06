/* include/riza-binder.h
 * RIZA OS - Phase 4: Binder IPC Kernel Interface
 */
#ifndef _RIZA_BINDER_H
#define _RIZA_BINDER_H

#include <stdint.h>
#include <sys/ioctl.h>
#include <linux/android/binder.h>

int riza_binder_open(const char *driver);
int riza_binder_become_context_manager(int fd);
int riza_binder_write_read(int fd, struct binder_write_read *bwr);

#endif
