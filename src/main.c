/* Window, OpenGL and frame loop. The interface itself is in src/ui. */
#include "platform/files.h"
#include "q_util.h"
#include "ui/app.h"
#include "ui/math.h"
#include "ui/theme.h"

#include "cimgui_impl.h"
#include <SDL3/SDL.h>
#ifdef __EMSCRIPTEN__
#include <SDL3/SDL_opengles2.h>
#include <emscripten.h>
#else
#include <SDL3/SDL_opengl.h>
#endif

static SDL_Window *window;
static SDL_GLContext gl;
static bool running = true;
static Uint64 draw_until;

/* Nothing on screen moves by itself, so stop drawing shortly after the last input. */
enum { SETTLE_MS = 1200 };

static void handle(const SDL_Event *e) {
    draw_until = SDL_GetTicks() + SETTLE_MS;
    if (e->type == SDL_EVENT_QUIT) running = false;
    ImGui_ImplSDL3_ProcessEvent(e);
    pe_app_event(e);
}

static bool awake(void) { return SDL_GetTicks() < draw_until || igGetIO_Nil()->WantTextInput || pe_app_busy(); }

static void draw(void) {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    igNewFrame();
    pe_app_frame();
    igRender();
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    const ImVec4_c back = ui_color(UI_PANEL);
    glViewport(0, 0, w, h);
    glClearColor(back.x, back.y, back.z, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(igGetDrawData());
    SDL_GL_SwapWindow(window);
}

static bool start(void) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) return false;
#ifdef __EMSCRIPTEN__
    const char *glsl = "#version 300 es";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
    const char *glsl = "#version 330 core";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window = SDL_CreateWindow("Parameter Estimation", 1440, 900,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) return false;
#ifndef __EMSCRIPTEN__
    SDL_SetWindowMinimumSize(window, 1024, 700);
#endif
    gl = SDL_GL_CreateContext(window);
    if (!gl || !SDL_GL_MakeCurrent(window, gl)) return false;
    SDL_GL_SetSwapInterval(1);

    igCreateContext(NULL);
    ImPlot_CreateContext();
    ImGuiIO *io = igGetIO_Nil();
    io->IniFilename = NULL;
    io->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    /* Framebuffer density is handled by the backend; only the remaining desktop scale is ours. */
    const f32 density = SDL_GetWindowPixelDensity(window);
    f32 scale = density > 0 ? SDL_GetWindowDisplayScale(window) / density : 1;
#ifdef __EMSCRIPTEN__
    scale = 1; /* the page is laid out in CSS pixels */
#endif
    ui_theme_init(scale > 0 ? scale : 1);
    ui_math_init();
    ui_theme_set(SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK);
    if (!ImGui_ImplSDL3_InitForOpenGL(window, gl) || !ImGui_ImplOpenGL3_Init(glsl)) return false;
    pe_files_init(window);
    draw_until = SDL_GetTicks() + SETTLE_MS;
    return pe_app_init();
}

#ifdef __EMSCRIPTEN__
static void web_frame(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) handle(&e);
    if (awake()) draw(); /* otherwise the browser keeps showing the last frame */
}

/* The page calls this after giving the app something that is not an SDL event. */
EMSCRIPTEN_KEEPALIVE void pe_web_wake(void) { draw_until = SDL_GetTicks() + SETTLE_MS; }
#endif

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    if (!start()) {
        SDL_Log("Could not start: %s", SDL_GetError());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Parameter Estimation could not start", SDL_GetError(), NULL);
        return 1;
    }
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(web_frame, 0, false);
#else
    while (running) {
        SDL_Event e;
        if (!awake() && SDL_WaitEvent(&e)) handle(&e);
        while (SDL_PollEvent(&e)) handle(&e);
        draw();
    }
    pe_app_shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImPlot_DestroyContext(NULL);
    igDestroyContext(NULL);
    SDL_GL_DestroyContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
#endif
    return 0;
}
