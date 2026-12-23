#pragma once

#include "q_util.h"

/* The help pages use a small part of Markdown: headings, paragraphs, bullets and fenced blocks,
 * one line per paragraph or bullet. Pages are embedded from help/. */
typedef enum { PE_HELP_HEADING, PE_HELP_PARAGRAPH, PE_HELP_BULLET, PE_HELP_CODE } PeHelpKind;

typedef struct {
    PeHelpKind kind;
    int level;        /* headings: 1 or 2 */
    const char *text; /* not terminated; code blocks include their last line end */
    int len;
    const char *tag;  /* code blocks: such as "csv valid" */
    int tag_len;
} PeHelpBlock;

/* Read the block at *cursor and move past it. False at the end of the page. */
bool pe_help_next(const char **cursor, PeHelpBlock *b);

/* "Header row" becomes "header-row". */
void pe_help_anchor(const char *heading, int len, char *out, size_t cap);

extern const u8 pe_help_data_format[], pe_help_model_language[];
