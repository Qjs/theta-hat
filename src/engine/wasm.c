/* The entry of the engine module. Everything it offers is in engine.h; this only takes a structure
 * apart, which JavaScript cannot pass. */
#include "engine/engine.h"

#include <emscripten.h>

EMSCRIPTEN_KEEPALIVE const unsigned char *pe_engine_chart_flat(PeEngine *e, const char *kind, const char *equation, const char *x_axis,
                                                               int curve, bool bands, bool dark, int width, int height) {
    return pe_engine_chart(e, &(PeEngineChart){kind, equation, x_axis, curve, bands, dark, width, height});
}
