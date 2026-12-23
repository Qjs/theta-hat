#ifndef PE_EXAMPLES_H
#define PE_EXAMPLES_H

/* Generated from examples/ by CMake. Texts end with a zero that the sizes do not count. */
typedef struct {
    const char *file; /* name shown for its data */
    const unsigned char *model, *data, *params;
    const unsigned int *model_size, *data_size, *params_size;
} PeExample;

extern const PeExample pe_examples[];
extern const int pe_examples_count;

#endif
