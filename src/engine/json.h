#ifndef PE_JSON_H
#define PE_JSON_H

#include <stdbool.h>
#include <stddef.h>

/* Writes JSON into a growing, terminated buffer. Start from {0}; the caller frees s. Without memory
 * failed is set and later calls do nothing. key is NULL inside arrays and at the top. */
typedef struct {
    char *s;
    size_t n, cap;
    bool failed;
    bool comma; /* something precedes the next value */
} PeJson;

void pe_json_open(PeJson *j, const char *key, char bracket); /* '{' or '[' */
void pe_json_close(PeJson *j, char bracket);
void pe_json_str(PeJson *j, const char *key, const char *value); /* NULL gives null */
void pe_json_num(PeJson *j, const char *key, double value);      /* reads back exactly; null when not finite */
void pe_json_int(PeJson *j, const char *key, long value);
void pe_json_bool(PeJson *j, const char *key, bool value);

#endif
