#include "cg.h"
#include "menu.h"
#include "physics.h"
#include "renderer.h"
#include "screen_receiver.h"
#include "track.h"

#include <stdint.h>

int main(void)
{
    cg_remote = false;
    if(!cg_init())
        return 1;

    track_init();
    if(!track_init_trees() || !renderer_init()) {
        cg_quit();
        return 1;
    }
    track_generate_trees();

    uint32_t stored = 0;
    if(save_read(SAVE_NAME, &stored, sizeof stored) != sizeof stored)
        stored = 0;
    uint32_t best_time = stored;
    if(!screen_receiver_init())
        ui_message("Screen Receiver", "Streaming unavailable");

    game_state_t game;
    physics_init(&game, best_time);
    menu_state_t menu;
    menu_init(&menu);

    int frames = 0, fps = 0;
    uint32_t previous_ms = cg_ms(), fps_ms = 0;
    bool running = true;

    while(running) {
        keys_update();
        uint32_t now = cg_ms();
        uint32_t dt = now - previous_ms;
        previous_ms = now;
        frames++;
        fps_ms += dt;
        if(fps_ms >= 1000) {
            fps = frames * 1000 / fps_ms;
            frames = 0;
            fps_ms = 0;
        }
        if(dt > MAX_FRAME_MS)
            dt = MAX_FRAME_MS;

        if(menu.state == STATE_PLAYING) {
            if(key_pressed(K_BACK)) {
                if(game.timer.best
                    && (!best_time || game.timer.best < best_time))
                    best_time = game.timer.best;
                physics_init(&game, best_time);
                menu.state = STATE_MAIN_MENU;
                menu.selection = 0;
                menu.redraw_background = true;
            }
            else {
                game_input_t input = {
                    key_down(K_UP) || key_down(K_8),
                    key_down(K_2) || key_down(K_DOWN),
                    ((key_down(K_RIGHT) || key_down(K_6)) ? 1 : 0)
                        - ((key_down(K_LEFT) || key_down(K_4)) ? 1 : 0),
                };
                physics_update(&game, &input, dt);
            }
        }
        else {
            menu_update(&menu);
            if(menu.state == STATE_PLAYING) {
                physics_init(&game, best_time);
            }
        }

        if(menu.state == STATE_EXIT) {
            running = false;
            continue;
        }
        bool changed = true;
        if(menu.state == STATE_PLAYING) {
            game.fps = fps;
            renderer_draw(&game);
        }
        else
            changed = menu_draw(&menu, &game);
        if(changed)
            dupdate();
        screen_receiver_tick();

        uint32_t spent = cg_ms() - now;
        cg_sleep_ms(spent < FRAME_MS - 1 ? FRAME_MS - spent : 1);
    }

    screen_receiver_shutdown();
    if(best_time != stored)
        save_write(SAVE_NAME, &best_time, sizeof best_time);
    cg_quit();
    return 0;
}
