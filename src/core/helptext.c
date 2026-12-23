#include "core/helptext.h"

#include <string.h>

static const char *line_end(const char *p) { return p + strcspn(p, "\n"); }
static const char *next_line(const char *p) {
    p = line_end(p);
    return *p ? p + 1 : p;
}

bool pe_help_next(const char **cursor, PeHelpBlock *b) {
    const char *p = *cursor;
    while (*p == '\n') p++;
    *cursor = p;
    if (!*p) return false;
    memset(b, 0, sizeof *b);
    if (!strncmp(p, "```", 3)) {
        b->kind = PE_HELP_CODE;
        b->tag = p + 3;
        b->tag_len = (int)(line_end(p) - b->tag);
        p = b->text = next_line(p);
        while (*p && strncmp(p, "```", 3) != 0) p = next_line(p);
        b->len = (int)(p - b->text);
        *cursor = next_line(p);
        return true;
    }
    if (*p == '#') {
        b->kind = PE_HELP_HEADING;
        while (*p == '#') p++, b->level++;
        while (*p == ' ') p++;
    } else if (!strncmp(p, "- ", 2)) {
        b->kind = PE_HELP_BULLET;
        p += 2;
    } else {
        b->kind = PE_HELP_PARAGRAPH;
    }
    b->text = p;
    b->len = (int)(line_end(p) - p);
    *cursor = next_line(p);
    return true;
}

void pe_help_anchor(const char *heading, int len, char *out, size_t cap) {
    size_t n = 0;
    for (int i = 0; i < len && n + 1 < cap; i++) {
        const char c = heading[i];
        out[n++] = c == ' ' ? '-' : c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
    }
    if (cap) out[n] = 0;
}
