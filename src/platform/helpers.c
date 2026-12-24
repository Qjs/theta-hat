#include "platform/helpers.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <stdio.h>

/* web/shell.html holds the page's side of these. */
bool pe_helpers_start(const u8 *job, size_t len, int id) {
    char js[96];
    snprintf(js, sizeof js, "peHelp(%lu,%lu,%d)", (unsigned long)(uintptr_t)job, (unsigned long)len, id);
    return emscripten_run_script_int(js) != 0;
}
void pe_helpers_stop(void) { emscripten_run_script("peHelpStop()"); }

static int from; /* of the last claim */
EMSCRIPTEN_KEEPALIVE int pe_web_boot_claim(int id, int most) { return pe_app_boot_claim(id, most, &from); }
EMSCRIPTEN_KEEPALIVE int pe_web_boot_from(void) { return from; }
EMSCRIPTEN_KEEPALIVE int pe_web_boot_put(int id, int first, int n, const f64 *results, int len) {
    return pe_app_boot_put(id, first, n, results, (size_t)len);
}
EMSCRIPTEN_KEEPALIVE void pe_web_boot_alone(void) { pe_app_boot_alone(); }
#else
bool pe_helpers_start(const u8 *job, size_t len, int id) {
    (void)job, (void)len, (void)id;
    return false;
}
void pe_helpers_stop(void) {}
#endif
