#ifndef PE_RASTER_H
#define PE_RASTER_H

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"

/* Draw what the window would show onto width x height RGBA pixels, without a graphics card. Colours
 * are laid over what is there already. Triangles with a corner more than a million pixels away or
 * not finite are left out. */
void pe_raster(const ImDrawData *data, unsigned char *rgba, int width, int height);

#endif
