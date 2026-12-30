#pragma once
// The desktop frontend's settings, their menu, and the last stage of the picture (display
// size, anti-aliasing, the menu drawn over it).
#include "hw/pad.h"
#include <SDL.h>

namespace settings {
void load(const char* path);
Uint32 window_flags();
void window_size(int* w, int* h);
int initial_scale(int fallback);
void attach(SDL_Window* win);                 // once the window and its GL context exist
bool event(const SDL_Event& e);               // true when the menu took it
void apply_pad(PadState& p, SDL_GameController* ctrl);   // the bound keys, mouse and pad
void options_row(PadState& p);                // our row in the game's Options menu
bool quit_requested();
bool menu_open();
// Around a frame: where the renderer should draw, and putting that on the window.
void frame_target(SDL_Window* win);
void finish_frame(SDL_Window* win);           // scales, anti-aliases, draws the menu; the caller swaps
bool wants_redraw();                          // with no new frame from the game
}
