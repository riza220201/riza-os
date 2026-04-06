/* include/riza-uidmgr.h
 * RIZA OS - Phase 4: UID allocation & Seccomp Sandbox
 */
#ifndef _RIZA_UIDMGR_H
#define _RIZA_UIDMGR_H

int riza_alloc_uid(const char *pkg_name);
int riza_uidmgr_setup_seccomp(void);

#endif
