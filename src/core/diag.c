#include "core/diag.h"

#include <stdarg.h>
#include <stdio.h>

void pe_diag_clear(PeDiags *d) {
    d->n = 0;
    d->total = 0;
}

void pe_diag_add(PeDiags *d, int line, int col, int len, const char *fmt, ...) {
    d->total++;
    if (d->n == (int)(sizeof d->items / sizeof d->items[0])) return;
    PeDiag *item = &d->items[d->n++];
    item->line = line;
    item->col = col;
    item->len = len;
    item->help = 0;
    va_list args;
    va_start(args, fmt);
    vsnprintf(item->msg, sizeof item->msg, fmt, args);
    va_end(args);
}

void pe_diag_help(PeDiags *d, const char *heading) {
    if (d->total && d->total == d->n) d->items[d->n - 1].help = heading;
}
