#include "engine/json.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put(PeJson *j, const char *s, size_t n) {
    if (j->failed) return;
    if (j->n + n >= j->cap) {
        const size_t cap = (j->cap + n + 256) * 2;
        char *bigger = realloc(j->s, cap);
        if (!bigger) {
            j->failed = true;
            return;
        }
        j->s = bigger;
        j->cap = cap;
    }
    memcpy(j->s + j->n, s, n);
    j->n += n;
    j->s[j->n] = 0;
}

static void quoted(PeJson *j, const char *s) {
    put(j, "\"", 1);
    while (*s) {
        size_t plain = 0;
        while ((unsigned char)s[plain] >= 0x20 && s[plain] != '"' && s[plain] != '\\') plain++;
        put(j, s, plain);
        s += plain;
        if (!*s) break;
        char escape[8];
        if (*s == '\n') strcpy(escape, "\\n");
        else if (*s == '"' || *s == '\\') snprintf(escape, sizeof escape, "\\%c", *s);
        else snprintf(escape, sizeof escape, "\\u%04x", (unsigned)(unsigned char)*s);
        put(j, escape, strlen(escape));
        s++;
    }
    put(j, "\"", 1);
}

/* The comma and key before a value. */
static void begin(PeJson *j, const char *key) {
    if (j->comma) put(j, ",", 1);
    if (key) {
        quoted(j, key);
        put(j, ":", 1);
    }
    j->comma = true;
}

void pe_json_open(PeJson *j, const char *key, char bracket) {
    begin(j, key);
    put(j, &bracket, 1);
    j->comma = false;
}

void pe_json_close(PeJson *j, char bracket) {
    put(j, &bracket, 1);
    j->comma = true;
}

static void plain(PeJson *j, const char *key, const char *text) {
    begin(j, key);
    put(j, text, strlen(text));
}

void pe_json_str(PeJson *j, const char *key, const char *value) {
    if (!value) {
        plain(j, key, "null");
        return;
    }
    begin(j, key);
    quoted(j, value);
}

void pe_json_num(PeJson *j, const char *key, double value) {
    char text[40] = "null";
    if (isfinite(value)) snprintf(text, sizeof text, "%.17g", value);
    plain(j, key, text);
}

void pe_json_int(PeJson *j, const char *key, long value) {
    char text[24];
    snprintf(text, sizeof text, "%ld", value);
    plain(j, key, text);
}

void pe_json_bool(PeJson *j, const char *key, bool value) { plain(j, key, value ? "true" : "false"); }
