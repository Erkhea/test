#ifndef CGRACE_SCREEN_RECEIVER_H
#define CGRACE_SCREEN_RECEIVER_H

#include <stdbool.h>

bool screen_receiver_init(void);
void screen_receiver_tick(void);
void screen_receiver_shutdown(void);

#endif
