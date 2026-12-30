#ifndef CGRACE_RENDERER_H
#define CGRACE_RENDERER_H

#include "game.h"

bool renderer_init(void);
void renderer_draw_menu_background(game_state_t const *game);
void renderer_draw(game_state_t const *game);

#endif
