#include "plot/raster.h"

#include <math.h>
#include <stdint.h>

/* Corners are snapped to 1/256 of a pixel, as graphics cards do. Whole numbers then decide exactly
 * which triangle owns a pixel on a shared edge. */
enum { SUB = 256 };
static const float FARTHEST = 1e6f;

typedef struct {
    int64_t x, y;
} Snap;

typedef struct {
    int x0, y0, x1, y1;
} Box; /* x1 and y1 are outside */

static float clampf(float v, float lo, float hi) { return v > lo ? (v < hi ? v : hi) : lo; } /* NaN gives lo */

static int64_t edge(Snap a, Snap b, Snap p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); }
/* A pixel centre exactly on an edge belongs to the triangle for which it is a top or left edge. */
static bool owns_edge(Snap a, Snap b) { return b.y < a.y || (b.y == a.y && b.x > a.x); }

static void texel(const ImTextureData *t, int x, int y, float out[4]) {
    x = x < 0 ? 0 : x >= t->Width ? t->Width - 1 : x;
    y = y < 0 ? 0 : y >= t->Height ? t->Height - 1 : y;
    const unsigned char *p = t->Pixels + ((size_t)y * (size_t)t->Width + (size_t)x) * (size_t)t->BytesPerPixel;
    for (int c = 0; c < 4; c++) out[c] = t->BytesPerPixel == 4 ? p[c] : c == 3 ? *p : 255;
}

/* Between texel centres the four nearest are mixed; ImGui's thin lines rely on it. */
static void sample(const ImTextureData *t, float u, float v, float out[4]) {
    const float x = clampf(u * (float)t->Width - 0.5f, -1, (float)t->Width), y = clampf(v * (float)t->Height - 0.5f, -1, (float)t->Height);
    const float fx = floorf(x), fy = floorf(y), ax = x - fx, ay = y - fy;
    float q[4][4];
    for (int i = 0; i < 4; i++) texel(t, (int)fx + i % 2, (int)fy + i / 2, q[i]);
    for (int c = 0; c < 4; c++)
        out[c] = (q[0][c] * (1 - ax) + q[1][c] * ax) * (1 - ay) + (q[2][c] * (1 - ax) + q[3][c] * ax) * ay;
}

static void blend(unsigned char *dst, const float src[4]) {
    const float a = src[3] / 255;
    for (int c = 0; c < 3; c++) dst[c] = (unsigned char)(src[c] * a + (float)dst[c] * (1 - a) + 0.5f);
    dst[3] = (unsigned char)(src[3] + (float)dst[3] * (1 - a) + 0.5f);
}

static int pixel_below(int64_t v) { return (int)(v >= 0 ? v / SUB : -((-v + SUB - 1) / SUB)); }

static void triangle(const ImDrawVert *v[3], ImVec2_c origin, const ImTextureData *tex, Box box, unsigned char *rgba, int width) {
    Snap s[3];
    for (int i = 0; i < 3; i++) {
        const float x = v[i]->pos.x - origin.x, y = v[i]->pos.y - origin.y;
        if (!(fabsf(x) <= FARTHEST && fabsf(y) <= FARTHEST)) return;
        s[i] = (Snap){llroundf(x * (float)SUB), llroundf(y * (float)SUB)};
    }
    int64_t area = edge(s[0], s[1], s[2]);
    if (!area) return;
    if (area < 0) {
        const Snap t = s[1];
        const ImDrawVert *w = v[1];
        s[1] = s[2];
        s[2] = t;
        v[1] = v[2];
        v[2] = w;
        area = -area;
    }
    for (int i = 0; i < 3; i++) { /* the box around all three corners, within the clip box */
        const Snap a = s[i], b = s[(i + 1) % 3], c = s[(i + 2) % 3];
        if (a.x <= b.x && a.x <= c.x && pixel_below(a.x) > box.x0) box.x0 = pixel_below(a.x);
        if (a.y <= b.y && a.y <= c.y && pixel_below(a.y) > box.y0) box.y0 = pixel_below(a.y);
        if (a.x >= b.x && a.x >= c.x && pixel_below(a.x) + 1 < box.x1) box.x1 = pixel_below(a.x) + 1;
        if (a.y >= b.y && a.y >= c.y && pixel_below(a.y) + 1 < box.y1) box.y1 = pixel_below(a.y) + 1;
    }
    const bool own[3] = {owns_edge(s[1], s[2]), owns_edge(s[2], s[0]), owns_edge(s[0], s[1])};
    float col[3][4];
    for (int i = 0; i < 3; i++)
        for (int c = 0; c < 4; c++) col[i][c] = (float)(v[i]->col >> (8 * c) & 255);
    for (int y = box.y0; y < box.y1; y++)
        for (int x = box.x0; x < box.x1; x++) {
            const Snap p = {(int64_t)x * SUB + SUB / 2, (int64_t)y * SUB + SUB / 2};
            const int64_t w[3] = {edge(s[1], s[2], p), edge(s[2], s[0], p), edge(s[0], s[1], p)};
            bool inside = true;
            for (int i = 0; i < 3; i++) inside = inside && (w[i] > 0 || (w[i] == 0 && own[i]));
            if (!inside) continue;
            float f[3], out[4], t[4];
            for (int i = 0; i < 3; i++) f[i] = (float)((double)w[i] / (double)area);
            for (int c = 0; c < 4; c++) out[c] = clampf(f[0] * col[0][c] + f[1] * col[1][c] + f[2] * col[2][c], 0, 255);
            if (tex) {
                sample(tex, f[0] * v[0]->uv.x + f[1] * v[1]->uv.x + f[2] * v[2]->uv.x,
                       f[0] * v[0]->uv.y + f[1] * v[1]->uv.y + f[2] * v[2]->uv.y, t);
                for (int c = 0; c < 4; c++) out[c] *= t[c] / 255;
            }
            blend(rgba + ((size_t)y * (size_t)width + (size_t)x) * 4, out);
        }
}

void pe_raster(const ImDrawData *data, unsigned char *rgba, int width, int height) {
    const ImVec2_c origin = data->DisplayPos;
    for (int l = 0; l < data->CmdLists.Size; l++) {
        const ImDrawList *list = data->CmdLists.Data[l];
        for (int k = 0; k < list->CmdBuffer.Size; k++) {
            const ImDrawCmd *cmd = &list->CmdBuffer.Data[k];
            if (cmd->UserCallback) continue;
            const Box box = {(int)clampf(cmd->ClipRect.x - origin.x, 0, (float)width), (int)clampf(cmd->ClipRect.y - origin.y, 0, (float)height),
                             (int)clampf(cmd->ClipRect.z - origin.x, 0, (float)width), (int)clampf(cmd->ClipRect.w - origin.y, 0, (float)height)};
            const ImTextureData *tex = cmd->TexRef._TexData;
            if (tex && (!tex->Pixels || tex->Width < 1 || tex->Height < 1)) tex = NULL;
            for (unsigned i = 0; i + 2 < cmd->ElemCount; i += 3) {
                const ImDrawVert *v[3];
                bool ok = true;
                for (unsigned c = 0; c < 3 && ok; c++) {
                    const size_t at = (size_t)cmd->IdxOffset + i + c;
                    ok = at < (size_t)list->IdxBuffer.Size;
                    const size_t corner = ok ? (size_t)cmd->VtxOffset + list->IdxBuffer.Data[at] : 0;
                    ok = ok && corner < (size_t)list->VtxBuffer.Size;
                    if (ok) v[c] = &list->VtxBuffer.Data[corner];
                }
                if (ok) triangle(v, origin, tex, box, rgba, width);
            }
        }
    }
}
