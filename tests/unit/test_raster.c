#include "plot/raster.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { W = 16, H = 12 };
static unsigned char *px; /* its exact size, so that the checked build notices any step outside */

static ImDrawVert vert(float x, float y, float u, float v, ImU32 col) { return (ImDrawVert){{x, y}, {u, v}, col}; }

/* Draw triangles in one command with a clip rectangle and a texture. */
static void draw(ImDrawVert *v, int nv, ImDrawIdx *idx, int ni, ImVec4_c clip, ImTextureData *tex) {
    ImDrawCmd cmd = {.ClipRect = clip, .TexRef = {tex, 0}, .ElemCount = (unsigned)ni};
    ImDrawList list = {0};
    list.CmdBuffer = (ImVector_ImDrawCmd){1, 1, &cmd};
    list.VtxBuffer = (ImVector_ImDrawVert){nv, nv, v};
    list.IdxBuffer = (ImVector_ImDrawIdx){ni, ni, idx};
    ImDrawList *lists[] = {&list};
    ImDrawData d = {.Valid = true, .DisplaySize = {W, H}, .FramebufferScale = {1, 1}};
    d.CmdLists = (ImVector_ImDrawListPtr){1, 1, lists};
    pe_raster(&d, px, W, H);
}
static void clear(void) {
    free(px);
    px = malloc(W * H * 4);
    for (int i = 0; i < W * H * 4; i++) px[i] = i % 4 == 3 ? 255 : 0;
}
static int red(int x, int y) { return px[(y * W + x) * 4]; }
static const ImVec4_c ALL = {0, 0, W, H};
static void quad(float x0, float y0, float x1, float y1, ImU32 col, ImVec4_c clip, ImTextureData *tex) {
    ImDrawVert v[] = {vert(x0, y0, 0, 0, col), vert(x1, y0, 1, 0, col), vert(x1, y1, 1, 1, col), vert(x0, y1, 0, 1, col)};
    ImDrawIdx i[] = {0, 1, 2, 0, 2, 3};
    draw(v, 4, i, 6, clip, tex);
}
#define RED 0xFF0000FFu
#define HALF_RED 0x800000FFu

static void test_raster_fills_exact_pixels(void) {
    clear();
    quad(2, 3, 7, 9, RED, ALL, NULL);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) TEST_ASSERT_EQUAL_INT(x >= 2 && x < 7 && y >= 3 && y < 9 ? 255 : 0, red(x, y));
}

/* Neighbouring triangles neither overlap nor leave a gap, even along edges that cross pixel centres. */
static void test_raster_shared_edges_draw_once(void) {
    clear();
    quad(0, 0, W, H, HALF_RED, ALL, NULL);
    for (int i = 0; i < W * H; i++) TEST_ASSERT_EQUAL_INT(128, px[4 * i]);
    clear();
    ImDrawVert v[] = {vert(0, 0, 0, 0, HALF_RED), vert(W, 0, 0, 0, HALF_RED), vert(W, H, 0, 0, HALF_RED), vert(0, H, 0, 0, HALF_RED),
                      vert(5.5f, 4.5f, 0, 0, HALF_RED)};
    ImDrawIdx i[] = {0, 1, 4, 2, 1, 4, 2, 3, 4, 0, 3, 4}; /* a fan, turning both ways */
    draw(v, 5, i, 12, ALL, NULL);
    for (int k = 0; k < W * H; k++) TEST_ASSERT_EQUAL_INT(128, px[4 * k]);
    TEST_ASSERT_EQUAL_INT(255, px[3]); /* the picture stays opaque */
}

static void test_raster_clips(void) {
    clear();
    quad(-50, -50, 100, 100, RED, (ImVec4_c){4, 5, 6, 8}, NULL);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) TEST_ASSERT_EQUAL_INT(x >= 4 && x < 6 && y >= 5 && y < 8 ? 255 : 0, red(x, y));
}

static void test_raster_textures(void) {
    unsigned char texels[4 * 3 * 4], alpha[4 * 3];
    for (int i = 0; i < 48; i++) texels[i] = i % 4 == 3 ? 255 : (unsigned char)(5 * i);
    for (int i = 0; i < 12; i++) alpha[i] = (unsigned char)(20 * i);
    ImTextureData t = {.Format = ImTextureFormat_RGBA32, .Width = 4, .Height = 3, .BytesPerPixel = 4, .Pixels = texels};
    clear();
    quad(6, 2, 10, 5, 0xFFFFFFFFu, ALL, &t);
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 4; x++) TEST_ASSERT_EQUAL_MEMORY(texels + (y * 4 + x) * 4, px + ((y + 2) * W + x + 6) * 4, 4);
    t.Format = ImTextureFormat_Alpha8;
    t.BytesPerPixel = 1;
    t.Pixels = alpha;
    clear();
    quad(6, 2, 10, 5, RED, ALL, &t);
    for (int i = 0; i < 12; i++) TEST_ASSERT_EQUAL_INT(alpha[i], red(6 + i % 4, 2 + i / 4));
}

static void test_raster_blends_corner_colours(void) {
    clear();
    ImDrawVert v[] = {vert(0, 0, 0, 0, 0xFF000000u), vert(W, 0, 0, 0, RED), vert(W, H, 0, 0, RED), vert(0, H, 0, 0, 0xFF000000u)};
    ImDrawIdx i[] = {0, 1, 2, 0, 2, 3};
    draw(v, 4, i, 6, ALL, NULL);
    for (int x = 0; x < W; x++) TEST_ASSERT_INT_WITHIN(1, (int)(255 * (x + 0.5) / (double)W), red(x, 7));
}

static void test_raster_survives_anything(void) {
    clear();
    const float odd[] = {NAN, INFINITY, -INFINITY, 1e30f, -1e30f, 1e6f, -1e6f, 0, 3, 999};
    for (int a = 0; a < 10; a++)
        for (int b = 0; b < 10; b++) {
            quad(odd[a], odd[b], odd[b], odd[a], RED, ALL, NULL);
            quad(1, 1, 5, 5, RED, (ImVec4_c){odd[a], odd[b], odd[b], odd[a]}, NULL);
        }
    ImDrawVert v[] = {vert(0, 0, 0, 0, RED), vert(4, 0, 0, 0, RED), vert(0, 4, 0, 0, RED)};
    ImDrawIdx far_away[] = {0, 1, 60000}, none[1] = {0};
    draw(v, 3, far_away, 3, ALL, NULL); /* not a corner of the list */
    draw(v, 3, none, 0, ALL, NULL);
    unsigned char texel[4] = {1, 2, 3, 4};
    ImTextureData t = {.Format = ImTextureFormat_RGBA32, .Width = 1, .Height = 1, .BytesPerPixel = 4, .Pixels = texel};
    v[1].uv.x = NAN;
    v[2].uv.y = 1e30f;
    ImDrawIdx i[] = {0, 1, 2};
    draw(v, 3, i, 3, ALL, &t);
    ImDrawData empty = {0};
    pe_raster(&empty, px, W, H);
    free(px);
    px = NULL;
}

void suite_raster(void) {
    RUN_TEST(test_raster_fills_exact_pixels);
    RUN_TEST(test_raster_shared_edges_draw_once);
    RUN_TEST(test_raster_clips);
    RUN_TEST(test_raster_textures);
    RUN_TEST(test_raster_blends_corner_colours);
    RUN_TEST(test_raster_survives_anything);
}
