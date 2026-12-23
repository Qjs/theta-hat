#include "core/number.h"
#include "q_util.h"

#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool digit(char c) { return c >= '0' && c <= '9'; }

size_t pe_number_length(const char *s, size_t len, char decimal) {
    size_t i = 0, digits = 0;
    while (i < len && digit(s[i])) i++, digits++;
    if (i < len && s[i] == decimal) {
        i++;
        while (i < len && digit(s[i])) i++, digits++;
    }
    if (!digits) return 0;
    if (i < len && (s[i] == 'e' || s[i] == 'E')) {
        size_t j = i + 1;
        if (j < len && (s[j] == '+' || s[j] == '-')) j++;
        if (j < len && digit(s[j])) {
            while (j < len && digit(s[j])) j++;
            i = j;
        }
    }
    return i;
}

bool pe_parse_number(const char *s, size_t len, bool decimal_comma, f64 *out) {
    while (len && (*s == ' ' || *s == '\t')) s++, len--;
    while (len && (s[len - 1] == ' ' || s[len - 1] == '\t')) len--;
    const char decimal = decimal_comma ? ',' : '.';
    size_t sign = len && (*s == '-' || *s == '+') ? 1 : 0;
    char text[512];
    size_t n = pe_number_length(s + sign, len - sign, decimal);
    if (!n || n + sign != len) return false;

    /* strtod rounds correctly but expects the locale's decimal mark, so give it that. */
    const char *point = localeconv()->decimal_point;
    size_t point_len = strlen(point), k = 0;
    if (len + point_len + 1 > sizeof text) return false;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == decimal) {
            memcpy(text + k, point, point_len);
            k += point_len;
        } else {
            text[k++] = s[i];
        }
    }
    text[k] = 0;
    char *end;
    f64 v = strtod(text, &end);
    if (*end || !isfinite(v)) return false;
    if (v == 0) /* too small to store? Zero itself has no other digit before its exponent */
        for (size_t i = 0; i < len && s[i] != 'e' && s[i] != 'E'; i++)
            if (s[i] >= '1' && s[i] <= '9') return false;
    *out = v;
    return true;
}
