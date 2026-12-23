#pragma once

#include "q_util.h"

#include <SDL3/SDL.h>

bool pe_app_init(void);
void pe_app_frame(void);                /* build one frame of the interface */
void pe_app_event(const SDL_Event *e);  /* events ImGui does not need */
bool pe_app_busy(void);                 /* keep drawing without input */
void pe_app_example_items(void);         /* menu items that load an example */
void pe_app_shutdown(void);
