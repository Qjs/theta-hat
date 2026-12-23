#ifndef PE_IMAGE_H
#define PE_IMAGE_H

#include "plot/chart.h"

enum { PE_IMAGE_MIN = 200, PE_IMAGE_MAX = 2000 }; /* of either side, in pixels */

/* The chart as width x height RGBA pixels, drawn without a window or graphics card. caption is a
 * line above it, or NULL; warn gives it the colour of a warning. The caller frees the result. NULL
 * with a message on failure. The same input gives the same pixels. */
unsigned char *pe_image_chart(const PeView *v, const PeChart *c, const char *caption, bool warn, int width, int height, bool dark,
                              PeDiags *d);

#endif
