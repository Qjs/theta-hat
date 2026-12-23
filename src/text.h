#pragma once

#include "q_util.h"

/* Text that grows as it is written. Start from {0}. */
typedef struct {
    char *s;
    size_t n, cap;
    bool failed;
} PeText;

void pe_text_put(PeText *t, const char *fmt, ...);
char *pe_text_finish(PeText *t); /* caller frees; NULL when memory ran out */
