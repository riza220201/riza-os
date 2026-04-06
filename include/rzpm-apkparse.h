/* include/rzpm-apkparse.h
 * RIZA OS - Phase 4: APK Parser & Native Lib Extractor
 * We rip the ZIP apart, harvest the AXML strings, and steal the .so files.
 */
#ifndef _RIZA_APKPARSE_H
#define _RIZA_APKPARSE_H

int rzpm_parse_apk(const char *apk_path, const char *pkg_name, const char *dest_dir);

#endif
