# RIZA OS - TOP LEVEL MAKEFILE (Phase 4 Extended)
ARCH         := arm64
CROSS_COMPILE := aarch64-linux-gnu-
CC           := $(CROSS_COMPILE)gcc

CFLAGS := -O2 -pipe -fPIE -Iinclude
LDFLAGS := -pie -Wl,-z,relro -Wl,-z,now

OUT_DIR := build

all: setup bionic_shim loader compositor svcmgr rzpm_tools binder_daemon policy

setup:
	mkdir -p $(OUT_DIR)/bin $(OUT_DIR)/lib $(OUT_DIR)/sbin

bionic_shim: src/bionic_shim.c
	$(CC) -shared -fPIC -o $(OUT_DIR)/lib/libbionic_shim.so src/bionic_shim.c -ldl

loader: src/android_loader.c src/riza-uidmgr.c
	$(CC) $(CFLAGS) -o $(OUT_DIR)/bin/android_launcher src/android_loader.c src/riza-uidmgr.c -lseccomp

compositor: src/riza-compositor.c src/riza-surfacebridge.c
	$(CC) $(CFLAGS) -o $(OUT_DIR)/bin/riza-compositor src/riza-compositor.c src/riza-surfacebridge.c -ldrm -lgbm -lEGL -lGLESv2

svcmgr: src/rizasvcmgr.c src/rizainit.c
	$(CC) $(CFLAGS) -o $(OUT_DIR)/sbin/rizasvcmgr src/rizasvcmgr.c
	$(CC) $(CFLAGS) -o $(OUT_DIR)/sbin/rizainit src/rizainit.c -lselinux

rzpm_tools: src/rzpm.c src/rzpm-apkparse.c
	$(CC) $(CFLAGS) -o $(OUT_DIR)/bin/rzpm src/rzpm.c src/rzpm-apkparse.c -lzip

binder_daemon: src/riza-servicemanager.c src/riza-binder.c
	$(CC) $(CFLAGS) -o $(OUT_DIR)/sbin/riza-servicemanager src/riza-servicemanager.c src/riza-binder.c

policy:
	checkmodule -M -m -o $(OUT_DIR)/riza.mod policy/riza.te
	semodule_package -o $(OUT_DIR)/riza.pp -m $(OUT_DIR)/riza.mod -f policy/riza_file_contexts

aosp-pull:
	@echo "[!] Pulling AOSP Prebuilts (Simulated)..."
	@cp $(AOSP_OUT)/system/bin/app_process64 $(OUT_DIR)/bin/ 2>/dev/null || echo "AOSP_OUT not set!"

clean:
	rm -rf $(OUT_DIR)
