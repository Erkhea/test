#ifndef CGRACE_MENU_H
#define CGRACE_MENU_H

#include "game.h"

typedef enum {
    STATE_MAIN_MENU,
    STATE_PLAYING,
    STATE_EXIT,
} app_state_t;

typedef struct {
    app_state_t state;
    int selection;
    bool redraw_background;
    bool coming_soon, drawn_coming_soon;
    int drawn_selection;
} menu_state_t;

void menu_init(menu_state_t *menu);
void menu_update(menu_state_t *menu);
bool menu_draw(menu_state_t *menu, game_state_t const *game);

#endif
