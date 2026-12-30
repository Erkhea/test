#ifndef CGRACE_PHYSICS_H
#define CGRACE_PHYSICS_H

#include "game.h"

void physics_init(game_state_t *game, uint32_t best_time);
void physics_update(game_state_t *game, game_input_t const *input, int32_t ms);

#endif
