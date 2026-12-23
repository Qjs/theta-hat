#ifndef PE_DIAG_H
#define PE_DIAG_H

#ifdef __cplusplus
extern "C" {
#endif

/* A message for the user. Lines and columns count from 1; line 0 means no location. */
typedef struct {
    int line, col, len;
    char msg[240];
} PeDiag;

/* Keeps the first 20 messages and counts them all. */
typedef struct {
    PeDiag items[20];
    int n;
    int total;
} PeDiags;

void pe_diag_clear(PeDiags *d);
#if defined(__GNUC__)
__attribute__((format(printf, 5, 6)))
#endif
void pe_diag_add(PeDiags *d, int line, int col, int len, const char *fmt, ...);

#ifdef __cplusplus
}
#endif
#endif
