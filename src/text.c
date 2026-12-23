#include "text.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

void pe_text_put(PeText *t, const char *fmt, ...) {
    for (int attempt = 0; attempt < 2 && !t->failed; attempt++) {
        va_list args;
        va_start(args, fmt);
        const int need = vsnprintf(t->s ? t->s + t->n : NULL, t->cap - t->n, fmt, args);
        va_end(args);
        if (need >= 0 && t->n + (size_t)need < t->cap) {
            t->n += (size_t)need;
            return;
        }
        const size_t cap = (t->cap + (size_t)MAX(need, 0) + 64) * 2;
        char *s = need < 0 ? NULL : realloc(t->s, cap);
        if (!s) {
            t->failed = true;
            return;
        }
        t->s = s;
        t->cap = cap;
    }
}

char *pe_text_finish(PeText *t) {
    if (!t->failed) return t->s;
    free(t->s);
    return NULL;
}
