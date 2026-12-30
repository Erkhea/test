#include "menu.h"

#include "cg.h"
#include "menu_art.h"
#include "renderer.h"

#define MENU_ITEM_COUNT 5

/* must match ROW_X, ROW_Y, ROW_W, ROW_H in tools/gen_menu.py */
#define ROW_X 20
#define ROW_Y 96
#define ROW_W 107
#define ROW_H 17

enum { ITEM_RACE, ITEM_CREATOR, ITEM_GARAGE, ITEM_SETTINGS, ITEM_EXIT };

static void set_state(menu_state_t *menu, app_state_t state)
{
    if(menu->state != state) {
        menu->state = state;
        menu->redraw_background = true;
    }
}

void menu_init(menu_state_t *menu)
{
    *menu = (menu_state_t){
        .state = STATE_MAIN_MENU,
        .redraw_background = true,
    };
}

void menu_update(menu_state_t *menu)
{
    switch(menu->state) {
    case STATE_MAIN_MENU:
        if(key_pressed(K_BACK)) {
            set_state(menu, STATE_EXIT);
            break;
        }
        if(key_pressed(K_UP) || key_pressed(K_DOWN))
            menu->coming_soon = false;
        if(key_pressed(K_UP))
            menu->selection = (menu->selection + MENU_ITEM_COUNT - 1)
                % MENU_ITEM_COUNT;
        if(key_pressed(K_DOWN))
            menu->selection = (menu->selection + 1) % MENU_ITEM_COUNT;
        if(key_pressed(K_EXE)) {
            switch(menu->selection) {
            case ITEM_RACE:
                set_state(menu, STATE_PLAYING);
                break;
            case ITEM_EXIT:
                set_state(menu, STATE_EXIT);
                break;
            default:    /* Unimplemented entries show the placeholder. */
                menu->coming_soon = true;
                break;
            }
        }
        break;

    case STATE_PLAYING:
    case STATE_EXIT:
        break;
    }
}

/* unpacks (count, colour) pairs into a w * h block of the screen */
static void blit_art(uint8_t const *rle, int x, int y, int w, int h)
{
    uint16_t *row = gint_vram + y * DWIDTH + x;
    int left = 0;
    uint16_t color = 0;
    for(int j = 0; j < h; j++, row += DWIDTH) {
        for(int i = 0; i < w;) {
            if(!left) {
                left = *rle++;
                color = art_palette[*rle++];
            }
            int n = left < w - i ? left : w - i;
            left -= n;
            while(n--)
                row[i++] = color;
        }
    }
}

/* only redraws when something changed, so an idle menu costs almost nothing */
static bool draw_main_menu(menu_state_t *menu)
{
    static uint8_t const *const rows[MENU_ITEM_COUNT] = {
        art_row0, art_row1, art_row2, art_row3, art_row4,
    };
    if(!menu->redraw_background && menu->selection == menu->drawn_selection
        && menu->coming_soon == menu->drawn_coming_soon)
        return false;
    blit_art(art_base, 0, 0, DWIDTH, DHEIGHT);
    blit_art(rows[menu->selection], ROW_X,
        ROW_Y + menu->selection * ROW_H, ROW_W, ROW_H);
    if(menu->coming_soon)
        blit_art(art_soon, ROW_X, 184, 107, 13);
    menu->drawn_selection = menu->selection;
    menu->drawn_coming_soon = menu->coming_soon;
    menu->redraw_background = false;
    return true;
}

bool menu_draw(menu_state_t *menu, game_state_t const *game)
{
    if(menu->state == STATE_MAIN_MENU)
        return draw_main_menu(menu);
    if(menu->redraw_background) {
        renderer_draw_menu_background(game);
        menu->redraw_background = false;
    }
    return true;
}
