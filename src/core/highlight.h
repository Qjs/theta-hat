#ifndef PE_HIGHLIGHT_H
#define PE_HIGHLIGHT_H

#include "core/model.h"

typedef enum {
    PE_HL_COMMENT, PE_HL_KEYWORD, PE_HL_FUNCTION, PE_HL_NUMBER,
    PE_HL_INPUT, PE_HL_PARAM, PE_HL_FIXED, PE_HL_EQUATION, PE_HL_OUTPUT, /* names, by their role in the model */
    PE_HL_COUNT
} PeHighlight;

typedef struct {
    int start, len;
    PeHighlight style;
} PeSpan;

/* Coloured pieces of whole lines of model text, in order and never overlapping. Text outside them
 * is plain. m may be NULL or belong to slightly older text. Returns the count, at most cap. */
int pe_highlight(const char *src, int len, const PeModel *m, PeSpan *out, int cap);

#endif
