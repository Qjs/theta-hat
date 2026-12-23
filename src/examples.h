#pragma once

#include "q_util.h"

/* Generated from examples/ by CMake. Texts end with a zero that the sizes do not count. */
typedef struct {
    const char *file; /* name shown for its data */
    const u8 *model, *data, *params;
    const u32 *model_size, *data_size, *params_size;
} PeExample;

extern const PeExample pe_examples[];
extern const int pe_examples_count;
