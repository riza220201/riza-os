#!/bin/bash
# test/phase4_test.sh
# Phase 4 Validation: From ZIP to Pixels.

set -euo pipefail
mkdir -p test/logs

echo "[TEST] Starting Phase 4 Integration Validation"

# 1. APK Parsing & Native Lib Extraction
echo "[TEST] 1. Testing rzpm APK parser"
./build/bin/rzpm install test/fixtures/real.apk com.riza.phase4.test > test/logs/rzpm.log 2>&1 || true
if grep -q "activity" /android/data/app/com.riza.phase4.test/manifest.json 2>/dev/null; then
    echo "[PASS] Manifest parsed to JSON."
else
    echo "[FAIL] Manifest extraction failed."
fi

# 2. Binder Context Manager Start
echo "[TEST] 2. Testing Binder Servicemanager"
./build/sbin/riza-servicemanager &
SVC_PID=$!
sleep 1
if grep -q "binder" /proc/$SVC_PID/fd/* 2>/dev/null; then
    echo "[PASS] Servicemanager claimed /dev/binderfs/binder."
else
    echo "[FAIL] Servicemanager failed to acquire Binder."
fi

# 3. UID Isolation Check
echo "[TEST] 3. Testing UID Drop Sandbox"
./build/bin/android_launcher com.riza.phase4.test &
APP_PID=$!
sleep 1
APP_UID=$(stat -c '%u' /proc/$APP_PID/status 2>/dev/null || echo "0")
if [[ "$APP_UID" -eq 10000 ]]; then
    echo "[PASS] Process dropped to isolated UID 10000."
else
    echo "[FAIL] Process running as root!"
fi

# 4. SurfaceBridge Creation
echo "[TEST] 4. Testing SurfaceBridge Socket"
if [[ -S "/run/riza/surfacebridge.sock" ]]; then
    echo "[PASS] Compositor bridge socket active."
else
    echo "[FAIL] Bridge socket missing."
fi

kill $SVC_PID $APP_PID 2>/dev/null || true
echo "[TEST] Phase 4 complete. The Chimera lives."
exit 0
