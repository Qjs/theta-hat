#include "core/highlight.h"
#include "q_util.h"
#include "core/number.h"

#include <string.h>

static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static bool digit(char c) { return c >= '0' && c <= '9'; }

/* The style of a word, or -1 for plain text. */
static int word_style(const char *word, const PeModel *m) {
    for (int i = 0; i < pe_function_count(); i++)
        if (!strcmp(word, pe_function_name(i))) return PE_HL_FUNCTION;
    if (pe_word_reserved(word)) return PE_HL_KEYWORD;
    const PeSymbol *s = m ? pe_model_find(m, word) : NULL;
    if (!s) {
        if (m)
            for (int i = 0; i < m->prog->nst; i++) {
                const int w = m->prog->st[i].weight_name;
                if (w >= 0 && !strcmp(m->prog->names[w], word)) return PE_HL_INPUT;
            }
        return -1;
    }
    switch (s->role) {
    case PE_INPUT: return PE_HL_INPUT;
    case PE_FIXED: return PE_HL_FIXED;
    case PE_EQUATION: return s->is_output ? PE_HL_OUTPUT : PE_HL_EQUATION;
    default: return PE_HL_PARAM;
    }
}

int pe_highlight(const char *src, int len, const PeModel *m, PeSpan *out, int cap) {
    int n = 0;
    bool after_objective = false;
    for (int i = 0; i < len && n < cap;) {
        const int start = i;
        const bool objective = after_objective;
        if (src[i] != ' ' && src[i] != '\t') after_objective = false;
        int style = -1;
        if (src[i] == '#') {
            while (i < len && src[i] != '\n') i++;
            style = PE_HL_COMMENT;
        } else if (letter(src[i])) {
            while (i < len && (letter(src[i]) || digit(src[i]) || src[i] == '_')) i++;
            char word[PE_NAME_CAP];
            const int size = i - start;
            if (size < PE_NAME_CAP) {
                memcpy(word, src + start, (size_t)size);
                word[size] = 0;
                style = word_style(word, m);
                if (objective && pe_objective_known(word)) style = PE_HL_KEYWORD;
                after_objective = !strcmp(word, "objective");
            }
        } else {
            const int number = (int)pe_number_length(src + i, (size_t)(len - i), '.');
            i += MAX(number, 1);
            if (number > 0) style = PE_HL_NUMBER;
        }
        if (style >= 0) out[n++] = (PeSpan){start, i - start, (PeHighlight)style};
    }
    return n;
}
