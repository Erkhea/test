#ifndef CGRACE_TRACK_H
#define CGRACE_TRACK_H

#include "game.h"

void track_init(void);
bool track_init_trees(void);
void track_generate_trees(void);
node_t const *track_nodes(void);
int const *track_gate_nodes(void);
tree_t const *track_trees(void);
int track_tree_count(void);
/* convex outlines of the island: 0 = beach, 1 = grass */
track_point_t const *track_coast(int which, int *count);
bool track_on_land(int32_t x_fp, int32_t y_fp);
int32_t track_wrap_heading(int32_t angle);
int track_sin_q8(int32_t heading);
int track_cos_q8(int32_t heading);
uint32_t track_isqrt(uint32_t value);

#endif
