#pragma once
/* Fingers on the window, turned into what Dear ImGui knows: a mouse and scrolling. */
#include "q_util.h"

#include <SDL3/SDL.h>

void pe_fingers_init(SDL_Window *window);
/* True for touch events, which nothing else needs to see. */
bool pe_fingers_event(const SDL_Event *e);
/* Call before each new frame. */
void pe_fingers_frame(void);
/* Does it need more frames without input? */
bool pe_fingers_busy(void);
/* Was the last input a finger, not a mouse? */
bool pe_fingers_used(void);
/* The next height pixels down hold a plot, which can be pinched, and dragged where the pane has
 * nothing to scroll. Call every frame just before drawing it. */
void pe_fingers_plot(f32 height);
