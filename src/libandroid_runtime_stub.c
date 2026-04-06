/* src/libandroid_runtime_stub.c
 * Dummy library to satisfy Android's dynamic linker if AOSP prebuilts are missing.
 * Compile: aarch64-linux-gnu-gcc -shared -fPIC -o libandroid_runtime.so src/libandroid_runtime_stub.c
 */
void _ZN7android14AndroidRuntime5startEPKcRKNS_6VectorINS_8String8EEEb() {
    /* android::AndroidRuntime::start(...) */
    while(1); /* Pretend we are running a VM */
}
