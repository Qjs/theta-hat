#pragma once

#include "q_util.h"

#include <SDL3/SDL.h>

typedef enum { PE_PANE_MODEL, PE_PANE_DATA, PE_PANE_PARAMETERS, PE_PANE_PLOTS, PE_PANES } PePane;

bool pe_app_init(void);
void pe_app_show(PePane pane);           /* bring it to the front where only one fits */
void pe_app_frame(void);                /* build one frame of the interface */
void pe_app_event(const SDL_Event *e);  /* events ImGui does not need */
bool pe_app_busy(void);                 /* keep drawing without input */
void pe_app_example_items(void);         /* menu items that load an example */
void pe_app_shutdown(void);
