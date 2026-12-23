#ifndef PE_NUMBER_H
#define PE_NUMBER_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Length of the unsigned decimal number at the start of s, or 0. "1.5e3x" gives 5. */
size_t pe_number_length(const char *s, size_t len, char decimal);

/* Read a whole string as a finite decimal number, ignoring surrounding spaces. Hexadecimal,
 * NaN, infinity, out-of-range values and trailing text are refused. Independent of the locale. */
bool pe_parse_number(const char *s, size_t len, bool decimal_comma, double *out);

#ifdef __cplusplus
}
#endif
#endif
