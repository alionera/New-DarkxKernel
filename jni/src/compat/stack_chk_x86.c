/*
 * Prebuilt x86/x86_64 curl archives reference a hidden __stack_chk_fail_local
 * symbol that newer NDK linkers no longer supply implicitly. Provide a local
 * definition so those untouched prebuilts can link.
 * Guarded to x86 ABIs from Android.mk; ARM builds are unaffected.
 */
#include <stdlib.h>

__attribute__((visibility("hidden"), noreturn))
void __stack_chk_fail_local(void) {
    abort();
}
