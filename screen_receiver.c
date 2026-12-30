#include "screen_receiver.h"

#include "cg.h"
#include "scrproto.h"
#include "scrusb.h"

#include <stdlib.h>

#ifndef CG_SIM
static scr_t *screen;
static uint8_t *screen_buffer;

bool screen_receiver_init(void)
{
    size_t needed = sizeof(scr_t) + (size_t)SCR_PACKET + 2u + 4096u;
    if(cg_ram_free() < needed)
        return false;

    screen = malloc(sizeof *screen);
    screen_buffer = malloc((size_t)SCR_PACKET + 2u);
    if(!screen || !screen_buffer
        || ((uintptr_t)screen_buffer & 3u) != 0) {
        free(screen_buffer);
        free(screen);
        screen_buffer = NULL;
        screen = NULL;
        return false;
    }

    scr_init(screen, screen_buffer);
    cg_clock_os();
    scr_usb_open(screen);
    return true;
}

void screen_receiver_tick(void)
{
    if(!screen)
        return;

    uint32_t now = cg_ms();
    scr_usb_lock();
    scr_tick(screen, now);
    scr_usb_unlock();

    if(!scr_room(screen, now))
        return;

    for(int y = 0; y < SCR_H; y++) {
        uint16_t const *row = gint_vram
            + (y + (DHEIGHT - SCR_H) / 2) * DWIDTH
            + (DWIDTH - SCR_W) / 2;
        scr_row(screen, y, row);
    }

    scr_usb_lock();
    scr_send(screen, cg_ms());
    scr_usb_unlock();
}

void screen_receiver_shutdown(void)
{
    if(!screen)
        return;

    scr_usb_close();
    free(screen_buffer);
    free(screen);
    screen_buffer = NULL;
    screen = NULL;
}

__attribute__((destructor)) static void screen_receiver_leave(void)
{
    screen_receiver_shutdown();
}
#else
bool screen_receiver_init(void)
{
    return true;
}

void screen_receiver_tick(void)
{
}

void screen_receiver_shutdown(void)
{
}
#endif
