#include "plot/raster.h"
#include "q_util.h"

#include <math.h>

/* Corners are snapped to 1/256 of a pixel, as graphics cards do. Whole numbers then decide exactly
 * which triangle owns a pixel on a shared edge. */
enum { SUB = 256 };
static const f32 FARTHEST = 1e6f;

typedef struct {
    s64 x, y;
} Snap;

typedef struct {
    int x0, y0, x1, y1;
} Box; /* x1 and y1 are outside */

static f32 clampf(f32 v, f32 lo, f32 hi) { return v > lo ? (v < hi ? v : hi) : lo; } /* NaN gives lo; with CLAMP it would give hi */

static s64 edge(Snap a, Snap b, Snap p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); }
/* A pixel centre exactly on an edge belongs to the triangle for which it is a top or left edge. */
static bool owns_edge(Snap a, Snap b) { return b.y < a.y || (b.y == a.y && b.x > a.x); }

static void texel(const ImTextureData *t, int x, int y, f32 out[4]) {
    x = CLAMP(x, 0, t->Width - 1);
    y = CLAMP(y, 0, t->Height - 1);
    const u8 *p = t->Pixels + ((size_t)y * (size_t)t->Width + (size_t)x) * (size_t)t->BytesPerPixel;
    for (int c = 0; c < 4; c++) out[c] = t->BytesPerPixel == 4 ? p[c] : c == 3 ? *p : 255;
}

/* Between texel centres the four nearest are mixed; ImGui's thin lines rely on it. */
static void sample(const ImTextureData *t, f32 u, f32 v, f32 out[4]) {
    const f32 x = clampf(u * (f32)t->Width - 0.5f, -1, (f32)t->Width), y = clampf(v * (f32)t->Height - 0.5f, -1, (f32)t->Height);
    const f32 fx = floorf(x), fy = floorf(y), ax = x - fx, ay = y - fy;
    f32 q[4][4];
    for (int i = 0; i < 4; i++) texel(t, (int)fx + i % 2, (int)fy + i / 2, q[i]);
    for (int c = 0; c < 4; c++)
        out[c] = (q[0][c] * (1 - ax) + q[1][c] * ax) * (1 - ay) + (q[2][c] * (1 - ax) + q[3][c] * ax) * ay;
}

static void blend(u8 *dst, const f32 src[4]) {
    const f32 a = src[3] / 255;
    for (int c = 0; c < 3; c++) dst[c] = (u8)(src[c] * a + (f32)dst[c] * (1 - a) + 0.5f);
    dst[3] = (u8)(src[3] + (f32)dst[3] * (1 - a) + 0.5f);
}

static int pixel_below(s64 v) { return (int)(v >= 0 ? v / SUB : -((-v + SUB - 1) / SUB)); }

static void triangle(const ImDrawVert *v[3], ImVec2_c origin, const ImTextureData *tex, Box box, u8 *rgba, int width) {
    Snap s[3];
    for (int i = 0; i < 3; i++) {
        const f32 x = v[i]->pos.x - origin.x, y = v[i]->pos.y - origin.y;
        if (!(fabsf(x) <= FARTHEST && fabsf(y) <= FARTHEST)) return;
        s[i] = (Snap){llroundf(x * (f32)SUB), llroundf(y * (f32)SUB)};
    }
    s64 area = edge(s[0], s[1], s[2]);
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
    f32 col[3][4];
    for (int i = 0; i < 3; i++)
        for (int c = 0; c < 4; c++) col[i][c] = (f32)(v[i]->col >> (8 * c) & 255);
    for (int y = box.y0; y < box.y1; y++)
        for (int x = box.x0; x < box.x1; x++) {
            const Snap p = {(s64)x * SUB + SUB / 2, (s64)y * SUB + SUB / 2};
            const s64 w[3] = {edge(s[1], s[2], p), edge(s[2], s[0], p), edge(s[0], s[1], p)};
            bool inside = true;
            for (int i = 0; i < 3; i++) inside = inside && (w[i] > 0 || (w[i] == 0 && own[i]));
            if (!inside) continue;
            f32 f[3], out[4], t[4];
            for (int i = 0; i < 3; i++) f[i] = (f32)((f64)w[i] / (f64)area);
            for (int c = 0; c < 4; c++) out[c] = clampf(f[0] * col[0][c] + f[1] * col[1][c] + f[2] * col[2][c], 0, 255);
            if (tex) {
                sample(tex, f[0] * v[0]->uv.x + f[1] * v[1]->uv.x + f[2] * v[2]->uv.x,
                       f[0] * v[0]->uv.y + f[1] * v[1]->uv.y + f[2] * v[2]->uv.y, t);
                for (int c = 0; c < 4; c++) out[c] *= t[c] / 255;
            }
            blend(rgba + ((size_t)y * (size_t)width + (size_t)x) * 4, out);
        }
}

void pe_raster(const ImDrawData *data, u8 *rgba, int width, int height) {
    const ImVec2_c origin = data->DisplayPos;
    for (int l = 0; l < data->CmdLists.Size; l++) {
        const ImDrawList *list = data->CmdLists.Data[l];
        for (int k = 0; k < list->CmdBuffer.Size; k++) {
            const ImDrawCmd *cmd = &list->CmdBuffer.Data[k];
            if (cmd->UserCallback) continue;
            const Box box = {(int)clampf(cmd->ClipRect.x - origin.x, 0, (f32)width), (int)clampf(cmd->ClipRect.y - origin.y, 0, (f32)height),
                             (int)clampf(cmd->ClipRect.z - origin.x, 0, (f32)width), (int)clampf(cmd->ClipRect.w - origin.y, 0, (f32)height)};
            const ImTextureData *tex = cmd->TexRef._TexData;
            if (tex && (!tex->Pixels || tex->Width < 1 || tex->Height < 1)) tex = NULL;
            for (u32 i = 0; i + 2 < cmd->ElemCount; i += 3) {
                const ImDrawVert *v[3];
                bool ok = true;
                for (u32 c = 0; c < 3 && ok; c++) {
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
