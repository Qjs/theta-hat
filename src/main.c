/* Window, OpenGL and frame loop. The interface itself is in src/ui. */
#include "platform/files.h"
#include "q_util.h"
#include "ui/app.h"
#include "ui/fingers.h"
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
#include <string.h>

static SDL_Window *window;
static SDL_GLContext gl;
static bool running = true;
static Uint64 draw_until;

/* Nothing on screen moves by itself, so stop drawing shortly after the last input. */
enum { SETTLE_MS = 1200 };

static void handle(const SDL_Event *e) {
    draw_until = SDL_GetTicks() + SETTLE_MS;
    if (e->type == SDL_EVENT_QUIT) running = false;
    if (pe_fingers_event(e)) return;
    ImGui_ImplSDL3_ProcessEvent(e);
    pe_app_event(e);
}

static bool awake(void) { return SDL_GetTicks() < draw_until || igGetIO_Nil()->WantTextInput || pe_app_busy() || pe_fingers_busy(); }

static void draw(void) {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    pe_fingers_frame();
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

#ifndef __EMSCRIPTEN__
extern const u8 pe_window_icon[];
extern const u32 pe_window_icon_size;

/* Some desktops take the icon from their own files instead, so failing here is no error. */
static void set_icon(void) {
    SDL_Surface *icon = SDL_LoadBMP_IO(SDL_IOFromConstMem(pe_window_icon, pe_window_icon_size), true);
    if (!icon) return;
    SDL_SetWindowIcon(window, icon);
    SDL_DestroySurface(icon);
}
#endif

static bool start(void) {
    SDL_SetAppMetadata("Theta-hat", PE_VERSION, "theta-hat");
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
    window = SDL_CreateWindow("Theta-hat", 1440, 900,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) return false;
#ifndef __EMSCRIPTEN__
    SDL_SetWindowMinimumSize(window, 1024, 700);
    set_icon();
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
    pe_fingers_init(window);
    draw_until = SDL_GetTicks() + SETTLE_MS;
    return pe_app_init();
}

#ifdef __EMSCRIPTEN__
static bool keyboard; /* the page shows the phone's own */

static void web_frame(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) handle(&e);
    if (awake()) draw(); /* otherwise the browser keeps showing the last frame */
    const bool wanted = igGetIO_Nil()->WantTextInput && pe_fingers_used();
    if (wanted == keyboard) return;
    keyboard = wanted;
    emscripten_run_script(wanted ? "peKeyboard(true)" : "peKeyboard(false)");
}

/* The page calls this when a finger has left. A browser shows its keyboard only while it handles a
 * touch, so what the tap leads to must be known before this returns: a tap takes several frames. */
EMSCRIPTEN_KEEPALIVE int pe_web_touched(void) {
    enum { FRAMES = 8 };
    for (int i = 0; i < FRAMES; i++) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) handle(&e);
        draw();
    }
    keyboard = igGetIO_Nil()->WantTextInput && pe_fingers_used();
    return keyboard;
}

/* Typed on the phone's keyboard: letters to take back, then text to add. */
EMSCRIPTEN_KEEPALIVE void pe_web_type(int back, const char *text) {
    ImGuiIO *io = igGetIO_Nil();
    draw_until = SDL_GetTicks() + SETTLE_MS;
    for (; back > 0; back--) {
        ImGuiIO_AddKeyEvent(io, ImGuiKey_Backspace, true);
        ImGuiIO_AddKeyEvent(io, ImGuiKey_Backspace, false);
    }
    while (*text) {
        char part[64];
        const size_t line = strcspn(text, "\n");
        size_t n = MIN(line, sizeof part - 1);
        while (n < line && n && ((u8)text[n] & 0xC0) == 0x80) n--; /* whole letters */
        memcpy(part, text, n);
        part[n] = 0;
        if (n) ImGuiIO_AddInputCharactersUTF8(io, part);
        text += n;
        if (*text != '\n') continue;
        ImGuiIO_AddKeyEvent(io, ImGuiKey_Enter, true);
        ImGuiIO_AddKeyEvent(io, ImGuiKey_Enter, false);
        text++;
    }
}

/* The user put the phone's keyboard away, which ends the typing. */
EMSCRIPTEN_KEEPALIVE void pe_web_keyboard_gone(void) {
    for (int i = 0; i < 2; i++) draw(); /* the last letters first */
    keyboard = false;
    igClearActiveID();
    for (int i = 0; i < 2; i++) draw(); /* until text is no longer wanted, or the keyboard would be asked for again */
    draw_until = SDL_GetTicks() + SETTLE_MS;
}

/* The page calls this after giving the app something that is not an SDL event. */
EMSCRIPTEN_KEEPALIVE void pe_web_wake(void) { draw_until = SDL_GetTicks() + SETTLE_MS; }
#endif

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    if (!start()) {
        SDL_Log("Could not start: %s", SDL_GetError());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Theta-hat could not start", SDL_GetError(), NULL);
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
