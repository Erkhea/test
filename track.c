#include "track.h"

#include <stdlib.h>

#define SUB TRACK_SUBDIVISIONS
#define STYLES TREE_STYLE_COUNT
#define WAYPOINTS ((int)(sizeof track_waypoints / sizeof *track_waypoints))
#define NODES (WAYPOINTS * SUB)

#include "track_data.h"

static int16_t const sine_5deg_q8[] = {
    0, 22, 44, 66, 88, 108, 128, 147, 165, 181,
    196, 210, 222, 232, 240, 247, 252, 255, 256,
};

_Static_assert(WAYPOINTS == TRACK_WAYPOINT_COUNT, "track waypoint count changed");

static node_t nodes[NODES];
static int gate_node[GATE_COUNT];
static tree_t *trees;
static int tree_count;

int32_t track_wrap_heading(int32_t a)
{
    a %= FULL_TURN_FP;
    return a < 0 ? a + FULL_TURN_FP : a;
}

static int sine_positive_q8(int32_t a)
{
    if(a >= 90 * FIX_ONE)
        return FIX_ONE;
    int i = a / ANGLE_STEP_FP;
    int low = sine_5deg_q8[i];
    return low + (sine_5deg_q8[i + 1] - low) * (a % ANGLE_STEP_FP) / ANGLE_STEP_FP;
}

int track_sin_q8(int32_t heading)
{
    int32_t a = track_wrap_heading(heading);
    int q = a / (90 * FIX_ONE);
    int32_t o = a % (90 * FIX_ONE);
    int v = sine_positive_q8(q & 1 ? 90 * FIX_ONE - o : o);
    return q & 2 ? -v : v;
}

int track_cos_q8(int32_t heading)
{
    return track_sin_q8(heading + 90 * FIX_ONE);
}

uint32_t track_isqrt(uint32_t v)
{
    uint32_t root = 0, bit = 1u << 30;
    while(bit > v)
        bit >>= 2;
    while(bit) {
        if(v >= root + bit) {
            v -= root + bit;
            root = (root >> 1) + bit;
        }
        else
            root >>= 1;
        bit >>= 2;
    }
    return root;
}

static int32_t catmull_rom_q8(int p0, int p1, int p2, int p3, int t)
{
    int t2 = t * t / FIX_ONE;
    int t3 = t2 * t / FIX_ONE;
    return (2 * p1 * FIX_ONE + (p2 - p0) * t
        + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2
        + (3 * p1 - p0 - 3 * p2 + p3) * t3) / 2;
}

static int32_t heading_from_vector(int32_t x, int32_t y)
{
    int32_t ax = abs(x), ay = abs(y);
    int best = 0, best_dot = -1;
    for(int i = 0; i <= 18; i++) {
        int dot = sine_5deg_q8[i] * ax + sine_5deg_q8[18 - i] * ay;
        if(dot > best_dot) {
            best_dot = dot;
            best = i;
        }
    }
    int32_t a = best * ANGLE_STEP_FP;
    if(x >= 0)
        return y >= 0 ? a : 180 * FIX_ONE - a;
    return y < 0 ? 180 * FIX_ONE + a : FULL_TURN_FP - a;
}

static void init_track(void)
{
    int n = WAYPOINTS;
    for(int s = 0; s < n; s++) {
        track_waypoint_t const *p0 = &track_waypoints[(s + n - 1) % n];
        track_waypoint_t const *p1 = &track_waypoints[s];
        track_waypoint_t const *p2 = &track_waypoints[(s + 1) % n];
        track_waypoint_t const *p3 = &track_waypoints[(s + 2) % n];
        for(int step = 0; step < SUB; step++) {
            int t = step * FIX_ONE / SUB;
            node_t *node = &nodes[s * SUB + step];
            node->x_fp = catmull_rom_q8(p0->x, p1->x, p2->x, p3->x, t);
            node->y_fp = catmull_rom_q8(p0->y, p1->y, p2->y, p3->y, t);
        }
        if(p1->gate >= 0)
            gate_node[p1->gate] = s * SUB;
    }
    int32_t distance = 0;
    for(int i = 0; i < NODES; i++) {
        node_t const *prev = &nodes[(i + NODES - 1) % NODES];
        node_t const *next = &nodes[(i + 1) % NODES];
        if(i) {
            int32_t dx = nodes[i].x_fp - prev->x_fp;
            int32_t dy = nodes[i].y_fp - prev->y_fp;
            int32_t len = track_isqrt(dx * dx + dy * dy);
            distance += len ? len : 1;
        }
        nodes[i].distance_fp = distance;
        int32_t tx = next->x_fp - prev->x_fp;
        int32_t ty = next->y_fp - prev->y_fp;
        int32_t len = track_isqrt(tx * tx + ty * ty);
        nodes[i].tx = len ? tx * FIX_ONE / len : 0;
        nodes[i].ty = len ? ty * FIX_ONE / len : FIX_ONE;
        nodes[i].heading_fp = heading_from_vector(nodes[i].tx, nodes[i].ty);
    }
}

static bool tree_clear(int at, int32_t x_fp, int32_t y_fp)
{
    int32_t x = x_fp / FIX_ONE, y = y_fp / FIX_ONE;
    int clearance = ROAD_HALF_WIDTH + TREE_RADIUS + 3;
    for(int i = 0; i < NODES; i++) {
        int sep = abs(i - at);
        if(sep < SUB * 2 || sep > NODES - SUB * 2)
            continue;
        int32_t dx = x - nodes[i].x_fp / FIX_ONE;
        int32_t dy = y - nodes[i].y_fp / FIX_ONE;
        if(dx * dx + dy * dy < clearance * clearance)
            return false;
    }
    int gap = TREE_RADIUS * 2 + 4;
    for(int i = 0; i < tree_count; i++) {
        int32_t dx = x - trees[i].x_fp / FIX_ONE;
        int32_t dy = y - trees[i].y_fp / FIX_ONE;
        if(dx * dx + dy * dy < gap * gap)
            return false;
    }
    return true;
}

static void init_tree_row(int side, uint32_t next_fp, uint32_t seed)
{
    for(int i = 0; i < NODES && tree_count < MAX_SCENERY; i++) {
        if((uint32_t)nodes[i].distance_fp < next_fp)
            continue;
        seed = seed * 1664525u + 1013904223u;
        int offset = TREE_OFFSET + (int)(seed % 7) - 3;
        int32_t x = nodes[i].x_fp + side * nodes[i].ty * offset;
        int32_t y = nodes[i].y_fp - side * nodes[i].tx * offset;
        if(tree_clear(i, x, y)) {
            trees[tree_count++] = (tree_t){ x, y, (seed >> 8) % STYLES,
                16 + ((seed >> 16) % 11), (seed >> 5) & 1 };
        }
        next_fp += (TREE_SPACING_MIN + (seed >> 24) % TREE_SPACING_VARIATION)
            * FIX_ONE;
    }
}

static bool inside(track_point_t const *shape, int count, int x, int y)
{
    for(int i = 0; i < count; i++) {
        track_point_t a = shape[i], b = shape[(i + 1) % count];
        if((int32_t)(b.x - a.x) * (y - a.y) - (int32_t)(b.y - a.y) * (x - a.x) < 0)
            return false;
    }
    return true;
}

track_point_t const *track_coast(int which, int *count)
{
    if(which) {
        *count = sizeof coast_grass / sizeof *coast_grass;
        return coast_grass;
    }
    *count = sizeof coast_sand / sizeof *coast_sand;
    return coast_sand;
}

bool track_on_land(int32_t x_fp, int32_t y_fp)
{
    int count;
    track_point_t const *sand = track_coast(0, &count);
    return inside(sand, count, x_fp / FIX_ONE, y_fp / FIX_ONE);
}

static bool road_within(int x, int y, int distance)
{
    for(int i = 0; i < NODES; i += 2) {
        int32_t dx = x - nodes[i].x_fp / FIX_ONE;
        int32_t dy = y - nodes[i].y_fp / FIX_ONE;
        if(dx * dx + dy * dy < distance * distance)
            return true;
    }
    return false;
}

/* fills the island with a jittered grid of trees, bushes, flowers and grass */
static void scatter(bool solid)
{
    int count;
    track_point_t const *grass = track_coast(1, &count);
    uint32_t seed = 0x2f6e2b1u;
    for(int gy = 0; gy < 1300; gy += 52) {
        for(int gx = 0; gx < 1800; gx += 52) {
            seed = seed * 1664525u + 1013904223u;
            int x = gx + (int)((seed >> 8) % 37) - 18;
            int y = gy + (int)((seed >> 16) % 37) - 18;
            int roll = (seed >> 24) % 100;
            int style = roll < 16 ? (int)((seed >> 4) % STYLES)
                : roll < 40 ? STYLE_BUSH : roll < 66 ? STYLE_FLOWERS : STYLE_TUFT;
            if(solid != (style < STYLES) || tree_count >= MAX_SCENERY
                || !inside(grass, count, x, y))
                continue;
            int clear = solid ? ROAD_HALF_WIDTH + 24
                : style == STYLE_BUSH ? ROAD_HALF_WIDTH + 12 : ROAD_HALF_WIDTH + 5;
            if(road_within(x, y, clear))
                continue;
            int height = solid ? 16 + (seed >> 12) % 11
                : style == STYLE_BUSH ? 7 + (seed >> 12) % 4
                : 4 + (seed >> 12) % 3;
            trees[tree_count++] = (tree_t){ x * FIX_ONE, y * FIX_ONE, style,
                height, (seed >> 5) & 1 };
        }
    }
}

void track_init(void)
{
    init_track();
}

bool track_init_trees(void)
{
    trees = malloc(MAX_SCENERY * sizeof *trees);
    return trees != NULL;
}

void track_generate_trees(void)
{
    init_tree_row(-1, 9 * FIX_ONE, 0x92d68ca2u);
    init_tree_row(1, 18 * FIX_ONE, 0x4b1d5a37u);
    scatter(true);      /* solid trees first: they matter most */
    scatter(false);
}

node_t const *track_nodes(void)
{
    return nodes;
}

int const *track_gate_nodes(void)
{
    return gate_node;
}

tree_t const *track_trees(void)
{
    return trees;
}

int track_tree_count(void)
{
    return tree_count;
}
