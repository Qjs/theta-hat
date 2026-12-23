#pragma once

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "q_util.h"

/* Draw what the window would show onto width x height RGBA pixels, without a graphics card. Colours
 * are laid over what is there already. Triangles with a corner more than a million pixels away or
 * not finite are left out. */
void pe_raster(const ImDrawData *data, u8 *rgba, int width, int height);
