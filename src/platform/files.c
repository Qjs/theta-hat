#include "platform/files.h"
#include "core/csv.h"
#include "q_util.h"
#include "ui/theme.h"

#include <stdio.h>
#include <string.h>

static SDL_Window *window;
static char *pasted;

/* What a text field gets to paste. ImGui drops tabs, which would join "1<tab>2" into 12. */
static const char *for_field(char *text) {
    SDL_free(pasted);
    pasted = text;
    for (char *p = pasted; p && *p; p++)
        if (*p == '\t') *p = ' ';
    return pasted ? pasted : "";
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

/* web/shell.html holds the page's side of these. Text is passed by address, never as script. */
static void call_page(const char *function, const char *a, const char *b) {
    char js[96];
    snprintf(js, sizeof js, "%s(%lu,%lu)", function, (unsigned long)(uintptr_t)a, (unsigned long)(uintptr_t)b);
    emscripten_run_script(js);
}

void pe_files_open(void) { call_page("peOpen", NULL, NULL); }
void pe_files_save(const char *name, const char *text) { call_page("peSave", name, text); }
bool pe_files_event(const SDL_Event *e) {
    (void)e;
    return false;
}

/* SDL keeps the web clipboard to itself, so copies go through the page, and pasted text arrives
 * from the page's paste event. */
static char *copied;

static void set_clipboard(ImGuiContext *ctx, const char *text) {
    (void)ctx;
    SDL_free(copied);
    copied = SDL_strdup(text);
    call_page("peCopy", text, NULL);
}
static const char *get_clipboard(ImGuiContext *ctx) {
    (void)ctx;
    return for_field(SDL_strdup(copied ? copied : ""));
}

EMSCRIPTEN_KEEPALIVE void pe_web_paste(const char *text) {
    SDL_free(copied);
    copied = SDL_strdup(text);
    if (!copied) return;
    ImGuiIO *io = igGetIO_Nil();
    if (io->WantTextInput) { /* the page kept this key to itself; the field asks for the text */
        ImGuiIO_AddKeyEvent(io, ImGuiKey_V, true);
        ImGuiIO_AddKeyEvent(io, ImGuiKey_V, false);
    } else {
        pe_app_pasted_text(copied);
    }
}
EMSCRIPTEN_KEEPALIVE void pe_web_file(const char *name, const void *bytes, int len) { pe_app_file(name, bytes, (size_t)len); }
EMSCRIPTEN_KEEPALIVE void pe_web_files_done(void) { pe_app_files_done(); }
EMSCRIPTEN_KEEPALIVE int pe_web_max_file(void) { return PE_MAX_FILE; }

void pe_files_init(SDL_Window *w) {
    window = w;
    igGetPlatformIO_Nil()->Platform_SetClipboardTextFn = set_clipboard;
    igGetPlatformIO_Nil()->Platform_GetClipboardTextFn = get_clipboard;
    igGetIO_Nil()->ConfigMacOSXBehaviors = emscripten_run_script_int("/Mac|iP/.test(navigator.platform) ? 1 : 0") != 0;
}

#else

static Uint32 opened_event; /* data1: SDL_strdup'd path, or NULL after the last one */
static bool dropping;

static const char *base_name(const char *path) {
    const char *s = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') s = p + 1;
    return s;
}

static void read_file(const char *path) {
    SDL_PathInfo info;
    const char *name = base_name(path);
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) {
        pe_app_file(name, NULL, 0);
        return;
    }
    if (info.size > PE_MAX_FILE) {
        pe_app_file(name, NULL, (size_t)info.size);
        return;
    }
    size_t len = 0;
    void *bytes = SDL_LoadFile(path, &len);
    pe_app_file(name, bytes, len);
    SDL_free(bytes);
}

/* May run on another thread, so it only posts events. */
static void on_open(void *user, const char *const *paths, int filter) {
    (void)user;
    (void)filter;
    if (!paths || !paths[0]) return;
    SDL_Event e;
    SDL_zero(e);
    e.type = opened_event;
    for (; *paths; paths++) {
        e.user.data1 = SDL_strdup(*paths);
        SDL_PushEvent(&e);
    }
    e.user.data1 = NULL;
    SDL_PushEvent(&e);
}

void pe_files_open(void) {
    static const SDL_DialogFileFilter filters[] = {{"Projects and data", "theta;csv;tsv;txt"}, {"All files", "*"}};
    SDL_ShowOpenFileDialog(on_open, NULL, window, filters, 2, NULL, true);
}

static void on_save(void *user, const char *const *paths, int filter) {
    (void)filter;
    char *text = user;
    if (paths && paths[0] && !SDL_SaveFile(paths[0], text, strlen(text)))
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The file was not saved", SDL_GetError(), NULL);
    SDL_free(text);
}

void pe_files_save(const char *name, const char *text) {
    static const SDL_DialogFileFilter csv = {"CSV", "csv"}, txt = {"Text", "txt"}, theta = {"Theta-hat project", "theta"};
    const char *dot = strrchr(name, '.');
    char *copy = SDL_strdup(text);
    if (copy) SDL_ShowSaveFileDialog(on_save, copy, window, dot && !strcmp(dot, ".csv") ? &csv : dot && !strcmp(dot, ".theta") ? &theta : &txt, 1, name);
}

static const char *get_clipboard(ImGuiContext *ctx) {
    (void)ctx;
    return for_field(SDL_GetClipboardText());
}

bool pe_files_event(const SDL_Event *e) {
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_V && (e->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) &&
        !igGetIO_Nil()->WantTextInput) {
        char *text = SDL_GetClipboardText();
        if (text) pe_app_pasted_text(text);
        SDL_free(text);
        return true;
    }
    if (e->type == opened_event) {
        if (e->user.data1) read_file(e->user.data1);
        else pe_app_files_done();
        SDL_free(e->user.data1);
        return true;
    }
    if (e->type == SDL_EVENT_DROP_BEGIN) {
        dropping = true;
        return true;
    }
    if (e->type == SDL_EVENT_DROP_FILE && e->drop.data) {
        read_file(e->drop.data);
        if (!dropping) pe_app_files_done();
        return true;
    }
    if (e->type == SDL_EVENT_DROP_COMPLETE) {
        dropping = false;
        pe_app_files_done();
        return true;
    }
    return false;
}

void pe_files_init(SDL_Window *w) {
    window = w;
    opened_event = SDL_RegisterEvents(1);
    igGetPlatformIO_Nil()->Platform_GetClipboardTextFn = get_clipboard;
}
#endif
