#include "plot/image.h"
#include "plot/raster.h"
#include "ui/theme.h"

#include <stdlib.h>
#include <string.h>

enum { FRAMES = 4 }; /* ImGui and ImPlot settle sizes and axes over the first few */

static bool drawable(const PeView *v, const PeChart *c, int width, int height, PeDiags *d) {
    const PeModel *m = v->model;
    if (width < PE_IMAGE_MIN || width > PE_IMAGE_MAX || height < PE_IMAGE_MIN || height > PE_IMAGE_MAX)
        pe_diag_add(d, 0, 0, 0, "A picture must be from %d to %d pixels wide and high.", PE_IMAGE_MIN, PE_IMAGE_MAX);
    else if (!m || !v->data) pe_diag_add(d, 0, 0, 0, "There is nothing to draw until the model and the data are valid.");
    else if (c->eq < 0 || c->eq >= m->neq) pe_diag_add(d, 0, 0, 0, "There is no such equation.");
    else if (c->input >= m->ninput || c->input < (c->kind == PE_CHART_RESIDUALS ? -1 : 0))
        pe_diag_add(d, 0, 0, 0, "This chart needs an input for its horizontal axis.");
    else if ((c->kind == PE_CHART_FIT || c->kind == PE_CHART_RESIDUALS) && !pe_equation_measured(m, c->eq))
        pe_diag_add(d, 0, 0, 0, "%s is not measured, so there is nothing to compare it with.", pe_equation_name(m, c->eq));
    else if (c->kind != PE_CHART_FIT && !v->params) pe_diag_add(d, 0, 0, 0, "This chart needs a fit.");
    else {
        bool inputs[PE_MAX_INPUTS], per_run;
        pe_plot_depends(m, c->eq, inputs, &per_run);
        if (c->input < 0 || inputs[c->input]) return true;
        pe_diag_add(d, 0, 0, 0, "%s does not depend on %s.", pe_equation_name(m, c->eq), pe_input_name(m, c->input));
    }
    return false;
}

/* What a graphics card would do with the font textures. Their pixels stay in memory, where the
 * rasterizer reads them. */
static void serve_textures(bool closing) {
    ImVector_ImTextureDataPtr *all = &igGetPlatformIO_Nil()->Textures;
    for (int i = 0; i < all->Size; i++) {
        ImTextureData *t = all->Data[i];
        if (closing || t->Status == ImTextureStatus_WantDestroy) {
            ImTextureData_SetTexID(t, 0);
            ImTextureData_SetStatus(t, ImTextureStatus_Destroyed);
        } else if (t->Status == ImTextureStatus_WantCreate || t->Status == ImTextureStatus_WantUpdates) {
            ImTextureData_SetTexID(t, 1);
            ImTextureData_SetStatus(t, ImTextureStatus_OK);
        }
    }
}

static void frame(const PeView *v, const PeChart *c, const char *caption, bool warn, ImVec2_c size) {
    igNewFrame();
    igSetNextWindowPos((ImVec2_c){0, 0}, 0, (ImVec2_c){0, 0});
    igSetNextWindowSize(size, 0);
    igPushStyleColor_Vec4(ImGuiCol_WindowBg, ui_color(UI_FIELD));
    igBegin("picture", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    if (caption) ui_text(warn ? UI_WARN : UI_DIM, caption);
    pe_chart_draw(v, c, igGetContentRegionAvail().y, false);
    igEnd();
    igPopStyleColor(1);
    igRender();
    serve_textures(false);
}

unsigned char *pe_image_chart(const PeView *v, const PeChart *c, const char *caption, bool warn, int width, int height, bool dark,
                              PeDiags *d) {
    if (!drawable(v, c, width, height, d)) return NULL;
    pe_chart_forget();
    unsigned char *px = NULL;
    if (!pe_chart_prepare(v, c).ok) {
        pe_diag_add(d, 0, 0, 0, "This chart could not be worked out.");
    } else if (!(px = calloc((size_t)width * (size_t)height, 4))) {
        pe_diag_add(d, 0, 0, 0, "There is not enough memory for this picture.");
    } else {
        ImGuiContext *const window = igGetCurrentContext();
        ImPlotContext *const plots = ImPlot_GetCurrentContext();
        ImGuiContext *own = igCreateContext(NULL);
        igSetCurrentContext(own);
        ImPlotContext *own_plots = ImPlot_CreateContext();
        ImPlot_SetCurrentContext(own_plots);
        ImGuiIO *io = igGetIO_Nil();
        io->IniFilename = io->LogFilename = NULL;
        io->BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
        io->DisplaySize = (ImVec2_c){(float)width, (float)height};
        io->DeltaTime = 1.0f / 60;
        float scale = (float)width / 800 < (float)height / 500 ? (float)width / 800 : (float)height / 500;
        ui_theme_init(scale < 1 ? 1 : scale);
        ui_theme_set(dark);
        for (int i = 0; i < FRAMES; i++) frame(v, c, caption, warn, io->DisplaySize);
        for (int i = 3; i < width * height * 4; i += 4) px[i] = 255;
        pe_raster(igGetDrawData(), px, width, height);
        serve_textures(true);
        ImPlot_DestroyContext(own_plots);
        igDestroyContext(own);
        igSetCurrentContext(window);
        ImPlot_SetCurrentContext(plots);
    }
    pe_chart_forget();
    return px;
}
