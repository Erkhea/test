#pragma GCC optimize("O3")
#include "cg.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CX (DWIDTH / 2)
#define HORIZON 65
#define FIX_ONE 256
#define MAX_FRAME_MS 100
#define FRAME_MS 16
#define ROAD_HALF_WIDTH 22
#define KERB_WIDTH 5
#define TREE_OFFSET (ROAD_HALF_WIDTH + 30)
#define TREE_RADIUS 3
#define TREE_SPACING_MIN 24
#define TREE_SPACING_VARIATION 5
#define TREE_RENDER_DISTANCE 700
#define CAR_HALF_WIDTH 11
#define CAR_HALF_LENGTH 8
#define MAX_REVERSE_SPEED (30 * FIX_ONE)
#define MAX_GRASS_REVERSE_SPEED (18 * FIX_ONE)
#define SUB 12
#define WAYPOINTS ((int)(sizeof track_waypoints / sizeof *track_waypoints))
#define NODES (WAYPOINTS * SUB)
#define GATE_COUNT 5
#define SAVE_NAME "RACER.SAV"
#define FLASH_MS 3000
#define NEAR_FP (24 * FIX_ONE)
#define DEPTH_K (6000 * FIX_ONE)
#define FOCAL 240
#define CAMERA_TRAIL 48
#define CAMERA_FOLLOW_MS 120
#define MAX_SPEED (100 * FIX_ONE)
#define FULL_TURN_FP (360 * FIX_ONE)
#define ANGLE_STEP_FP (5 * FIX_ONE)
/* tree sprites: 4 mip levels of SW x SH */
#define SW 104
#define SH 128
#define STYLES 3
#define MIPS 4
#define KEY 0xf81f
#define CITY_TOP 30
#define CITY_ROWS (HORIZON + 2 - CITY_TOP)

#define SKY             C_RGB(11, 22, 31)
#define SKY_CLOUD       C_RGB(30, 31, 31)
#define SKY_CLOUD_SHADE C_RGB(22, 28, 31)
#define GRASS           C_RGB(1, 23, 3)
#define ROAD            C_RGB(8, 8, 9)
#define ROAD_DARK       C_RGB(7, 7, 8)
#define KERB_RED        C_RGB(29, 3, 3)
#define CHECKPOINT      C_RGB(31, 23, 4)
#define CAR_BODY        C_RGB(28, 3, 4)
#define CAR_BODY_LIGHT  C_RGB(31, 7, 5)
#define CAR_DARK        C_RGB(3, 4, 6)
#define CAR_METAL       C_RGB(18, 20, 22)
#define CAR_GLASS       C_RGB(4, 19, 29)
#define CAR_GLASS_HI    C_RGB(18, 29, 31)
#define CAR_LAMP        C_RGB(31, 24, 8)
#define TREE_SHADOW     C_RGB(0, 15, 2)

typedef struct { int16_t x, y; int8_t gate; } track_waypoint_t;
typedef struct { int16_t x; uint8_t width, height, style; } building_t;
typedef struct { int32_t x_fp, y_fp; uint8_t style, height, mirror; } tree_t;
typedef struct {
    int32_t x_fp, y_fp, distance_fp, heading_fp;
    int16_t tx, ty;
} node_t;
typedef struct { int32_t r, f; } cpoint_t;
typedef struct { cpoint_t c; int32_t nr, nf; } cnode_t;
typedef struct { int32_t x, y, sin, cos; } camera_t;
typedef struct {
    uint32_t lap, last, best;    /* ms; 0 = no time yet */
    int flash;
    bool running, record;
} laptimer_t;
typedef enum { SURFACE_ASPHALT, SURFACE_KERB, SURFACE_GRASS } surface_t;

static track_waypoint_t const track_waypoints[] = {
    { 400,  60, 0 },
    { 340,  60, -1 }, { 280,  58, -1 }, { 220,  55, -1 },
    { 160,  50, -1 }, { 110,  48, -1 }, {  75,  50, -1 },
    {  48,  62, -1 }, {  32,  82, -1 }, {  30, 108, -1 },
    {  40, 130, -1 }, {  68, 142, -1 }, {  92, 150, -1 },
    { 108, 165, -1 }, { 112, 183, 1 }, { 106, 210, -1 },
    {  92, 240, -1 }, {  78, 275, -1 }, {  72, 310, -1 },
    {  80, 342, -1 }, { 100, 368, -1 }, { 130, 380, -1 },
    { 160, 378, -1 }, { 184, 362, -1 }, { 198, 336, -1 },
    { 205, 310, -1 }, { 224, 292, -1 }, { 250, 288, 2 },
    { 274, 308, -1 }, { 297, 342, -1 }, { 325, 368, -1 },
    { 360, 380, -1 }, { 400, 382, -1 }, { 438, 378, -1 },
    { 468, 365, -1 }, { 488, 345, -1 }, { 495, 322, -1 },
    { 490, 305, -1 }, { 475, 296, 3 }, { 445, 284, -1 },
    { 405, 273, -1 }, { 360, 264, -1 }, { 315, 257, -1 },
    { 275, 252, -1 }, { 240, 246, -1 }, { 213, 235, -1 },
    { 192, 220, -1 }, { 180, 202, -1 }, { 184, 188, -1 },
    { 203, 180, -1 }, { 232, 180, -1 }, { 270, 184, -1 },
    { 310, 195, -1 }, { 350, 203, -1 }, { 390, 203, -1 },
    { 430, 195, -1 }, { 466, 184, -1 }, { 500, 184, 4 },
    { 530, 200, -1 }, { 555, 225, -1 }, { 580, 255, -1 },
    { 607, 275, -1 }, { 632, 279, -1 }, { 655, 267, -1 },
    { 674, 245, -1 }, { 684, 220, -1 }, { 684, 195, -1 },
    { 675, 172, -1 }, { 658, 151, -1 }, { 635, 140, -1 },
    { 610, 137, -1 }, { 585, 132, -1 }, { 555, 125, -1 },
    { 525, 116, -1 }, { 495, 105, -1 }, { 465,  88, -1 },
    { 435,  72, -1 },
};

static building_t const skyline[] = {
    { 0, 20, 14, 0 }, { 18, 24, 21, 1 }, { 40, 19, 16, 2 },
    { 58, 31, 26, 3 }, { 88, 17, 18, 0 }, { 104, 26, 23, 4 },
    { 130, 20, 15, 1 }, { 150, 30, 27, 2 }, { 179, 15, 17, 3 },
    { 194, 27, 22, 0 }, { 220, 23, 25, 4 }, { 243, 18, 14, 1 },
    { 260, 33, 28, 2 }, { 292, 17, 19, 3 }, { 308, 24, 16, 0 },
    { 331, 30, 24, 1 }, { 360, 19, 14, 2 }, { 378, 18, 21, 3 },
};

static int16_t const sine_5deg_q8[] = {
    0, 22, 44, 66, 88, 108, 128, 147, 165, 181,
    196, 210, 222, 232, 240, 247, 252, 255, 256,
};

static int const building_colors[] = {
    C_RGB(4, 8, 17), C_RGB(6, 11, 23), C_RGB(8, 10, 20),
    C_RGB(11, 10, 22), C_RGB(5, 13, 24),
};

/* outline, dark, mid, light, highlight */
static uint16_t const leaf_tones[STYLES][5] = {
    { C_RGB(1,7,2), C_RGB(2,12,3), C_RGB(4,18,3), C_RGB(8,24,4), C_RGB(15,29,7) },
    { C_RGB(0,5,4), C_RGB(1,9,7), C_RGB(2,14,9), C_RGB(5,19,11), C_RGB(10,24,14) },
    { C_RGB(4,7,1), C_RGB(8,13,2), C_RGB(13,19,2), C_RGB(20,24,3), C_RGB(27,29,9) },
};
static uint16_t const trunk_tones[3] = {
    C_RGB(8, 4, 2), C_RGB(15, 8, 3), C_RGB(23, 14, 6),
};

static node_t nodes[NODES];
static int gate_node[GATE_COUNT];
static tree_t *trees;
static int tree_count;
static uint16_t *sprites[STYLES][MIPS];
static uint16_t *city;
static int nearest_index;

static int32_t wrap_heading(int32_t a)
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

static int sin_q8(int32_t heading)
{
    int32_t a = wrap_heading(heading);
    int q = a / (90 * FIX_ONE);
    int32_t o = a % (90 * FIX_ONE);
    int v = sine_positive_q8(q & 1 ? 90 * FIX_ONE - o : o);
    return q & 2 ? -v : v;
}

static int cos_q8(int32_t heading)
{
    return sin_q8(heading + 90 * FIX_ONE);
}

static uint32_t isqrt(uint32_t v)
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
            int32_t len = isqrt(dx * dx + dy * dy);
            distance += len ? len : 1;
        }
        nodes[i].distance_fp = distance;
        int32_t tx = next->x_fp - prev->x_fp;
        int32_t ty = next->y_fp - prev->y_fp;
        int32_t len = isqrt(tx * tx + ty * ty);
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
    for(int i = 0; i < NODES && tree_count < NODES; i++) {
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

/* ---- tree art, painted once at start-up ---- */

static uint32_t noise(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h >> 16;
}

/* leaf tone 0..4 at (x, y), or -1 for empty */
static int leaf_tone(int style, int x, int y)
{
    static int8_t const oak[][3] = {
        {52,40,30}, {29,58,24}, {75,58,24}, {52,72,27}, {33,37,18},
        {71,35,19}, {52,21,19}, {42,56,20}, {67,72,19},
    };
    static int8_t const poplar[][3] = {
        {52,22,18}, {45,42,23}, {62,52,22}, {49,68,28}, {62,84,19}, {39,88,17},
    };
    static int8_t const pine[][3] = {   /* apex, base, half width */
        {70,112,50}, {46,93,42}, {23,70,33}, {1,45,23},
    };
    int light = -999;
    if(style == 1) {
        for(int i = 0; i < 4; i++) {
            int top = pine[i][0], base = pine[i][1] - (int)(noise(x / 5, i) % 9);
            if(y < top || y > base)
                continue;
            int half = 2 + pine[i][2] * (y - top) / (pine[i][1] - top);
            int dx = x - SW / 2;
            if(abs(dx) > half - (int)(noise(x / 3, y / 3) % 5))
                continue;
            light = 15 - dx * 60 / half - (y - top) * 50 / (base - top);
            if(i < 3 && y < pine[i + 1][1] + 7)
                light -= 75;    /* shade cast by the tier above */
        }
    }
    else {
        int8_t const (*blob)[3] = style == 0 ? oak : poplar;
        int count = style == 0 ? 9 : 6;
        for(int i = 0; i < count; i++) {
            int dx = x - blob[i][0], dy = y - blob[i][1];
            int r = blob[i][2] + (int)(noise(x / 5, y / 5) % 7) - 4;
            if(dx * dx + dy * dy <= r * r)
                light = (-dx - 2 * dy) * 55 / r - (y - 50);
        }
    }
    if(light == -999)
        return -1;
    light += (int)(noise(x / 3 + 71, y / 3) % 80) - 40
        + (int)(noise(x, y) % 30) - 15;
    return light > 70 ? 4 : light > 20 ? 3 : light > -35 ? 2 : 1;
}

static void paint_tree(int style, uint16_t *out)
{
    int trunk_top = style == 1 ? 100 : 74;
    for(int y = 0; y < SH; y++) {
        for(int x = 0; x < SW; x++) {
            uint16_t color = KEY;
            int tone = leaf_tone(style, x, y);
            if(tone >= 0) {
                if(leaf_tone(style, x - 2, y) < 0 || leaf_tone(style, x + 2, y) < 0
                    || leaf_tone(style, x, y + 2) < 0)
                    tone = tone > 2 ? 2 : 0;
                color = leaf_tones[style][tone];
            }
            else if(y >= trunk_top) {
                int half = 6 + (y > 116 ? (y - 116) / 2 : 0);
                int dx = x - SW / 2;
                if(abs(dx) <= half) {
                    int t = dx < -half / 3 ? 2 : dx > half / 3 ? 0 : 1;
                    if(t && noise(x / 2, y / 5) % 4 == 0)
                        t--;    /* bark */
                    color = trunk_tones[t];
                }
            }
            out[y * SW + x] = color;
        }
    }
}

/* half size: average the solid pixels of each 2x2 block */
static void shrink(uint16_t const *in, uint16_t *out, int w, int h)
{
    for(int y = 0; y < h / 2; y++) {
        for(int x = 0; x < w / 2; x++) {
            int r = 0, g = 0, b = 0, n = 0;
            for(int k = 0; k < 4; k++) {
                uint16_t c = in[(2 * y + k / 2) * w + 2 * x + k % 2];
                if(c == KEY)
                    continue;
                r += c >> 11;
                g += (c >> 5) & 63;
                b += c & 31;
                n++;
            }
            out[y * (w / 2) + x] = n < 2 ? KEY
                : (uint16_t)((r / n) << 11 | (g / n) << 5 | (b / n));
        }
    }
}

static bool init_sprites(void)
{
    for(int s = 0; s < STYLES; s++) {
        for(int m = 0; m < MIPS; m++) {
            sprites[s][m] = malloc((SW >> m) * (SH >> m) * 2);
            if(!sprites[s][m])
                return false;
            if(m == 0)
                paint_tree(s, sprites[s][0]);
            else
                shrink(sprites[s][m - 1], sprites[s][m],
                    SW >> (m - 1), SH >> (m - 1));
        }
    }
    return true;
}

/* ---- fast drawing into VRAM ---- */

static void fill_span(uint16_t *p, int n, uint16_t c)
{
    if(n > 0 && ((uintptr_t)p & 2)) {
        *p++ = c;
        n--;
    }
    uint32_t *q = (uint32_t *)p;
    uint32_t cc = (uint32_t)c << 16 | c;
    for(int i = n >> 1; i > 0; i--)
        *q++ = cc;
    if(n > 0 && (n & 1))
        *(uint16_t *)q = c;
}

static void hspan(int y, int x1, int x2, uint16_t c)
{
    if(y < 0 || y >= DHEIGHT)
        return;
    if(x1 < 0)
        x1 = 0;
    if(x2 >= DWIDTH)
        x2 = DWIDTH - 1;
    fill_span(gint_vram + y * DWIDTH + x1, x2 - x1 + 1, c);
}

static void fill_convex(int const *x, int const *y, int n, uint16_t color)
{
    static int16_t left[DHEIGHT], right[DHEIGHT];
    int top = y[0], bottom = y[0];
    for(int i = 1; i < n; i++) {
        if(y[i] < top)
            top = y[i];
        if(y[i] > bottom)
            bottom = y[i];
    }
    if(top < 0)
        top = 0;
    if(bottom >= DHEIGHT)
        bottom = DHEIGHT - 1;
    for(int row = top; row <= bottom; row++) {
        left[row] = DWIDTH;
        right[row] = -1;
    }
    for(int i = 0; i < n; i++) {
        int j = i + 1 == n ? 0 : i + 1;
        int a = y[i] <= y[j] ? i : j, b = a == i ? j : i;
        int y0 = y[a] < top ? top : y[a];
        int y1 = y[b] > bottom ? bottom : y[b];
        if(y0 > y1)
            continue;
        int flat = y[a] == y[b];
        int32_t step = flat ? 0 : (x[b] - x[a]) * 65536 / (y[b] - y[a]);
        int32_t at = x[a] * 65536 + 32768 + step * (y0 - y[a]);
        for(int row = y0; row <= y1; row++, at += step) {
            int lo = at >> 16, hi = lo;
            if(flat) {
                lo = x[a] < x[b] ? x[a] : x[b];
                hi = x[a] < x[b] ? x[b] : x[a];
            }
            if(lo < 0)
                lo = 0;
            if(hi >= DWIDTH)
                hi = DWIDTH - 1;
            if(lo < left[row])
                left[row] = lo;
            if(hi > right[row])
                right[row] = hi;
        }
    }
    for(int row = top; row <= bottom; row++)
        if(right[row] >= left[row])
            fill_span(gint_vram + row * DWIDTH + left[row],
                right[row] - left[row] + 1, color);
}

/* ---- world ---- */

static cpoint_t to_camera(int32_t x, int32_t y, camera_t const *cam)
{
    int32_t dx = x - cam->x, dy = y - cam->y;
    return (cpoint_t){ (dx * cam->cos - dy * cam->sin) / FIX_ONE,
        (dx * cam->sin + dy * cam->cos) / FIX_ONE };
}

static cnode_t camera_node(int i, camera_t const *cam)
{
    node_t const *n = &nodes[i];
    return (cnode_t){ to_camera(n->x_fp, n->y_fp, cam),
        (n->ty * cam->cos + n->tx * cam->sin) / FIX_ONE,
        (n->ty * cam->sin - n->tx * cam->cos) / FIX_ONE };
}

static cpoint_t offset(cnode_t const *n, int by)
{
    return (cpoint_t){ n->c.r + n->nr * by, n->c.f + n->nf * by };
}

static void project(cpoint_t p, int *x, int *y)
{
    *x = CX + p.r * FOCAL / p.f;
    *y = HORIZON + DEPTH_K / p.f;
}

/* quad with near-plane clipping */
static void draw_quad(cpoint_t a, cpoint_t b, cpoint_t c, cpoint_t d, int color)
{
    cpoint_t const in[4] = { a, b, c, d };
    int x[8], y[8], n = 0;
    cpoint_t prev = in[3];
    for(int i = 0; i < 4; i++) {
        cpoint_t cur = in[i];
        if((prev.f >= NEAR_FP) != (cur.f >= NEAR_FP)) {
            cpoint_t cut = { prev.r + (int32_t)((int64_t)(NEAR_FP - prev.f)
                * (cur.r - prev.r) / (cur.f - prev.f)), NEAR_FP };
            project(cut, &x[n], &y[n]);
            n++;
        }
        if(cur.f >= NEAR_FP) {
            project(cur, &x[n], &y[n]);
            n++;
        }
        prev = cur;
    }
    if(n >= 3)
        fill_convex(x, y, n, color);
}

static void draw_line(cpoint_t a, cpoint_t b, int color)
{
    if(a.f < NEAR_FP && b.f < NEAR_FP)
        return;
    if(a.f < NEAR_FP || b.f < NEAR_FP) {
        cpoint_t *out = a.f < NEAR_FP ? &a : &b;
        cpoint_t in = a.f < NEAR_FP ? b : a;
        out->r = in.r + (int32_t)((int64_t)(NEAR_FP - in.f)
            * (out->r - in.r) / (out->f - in.f));
        out->f = NEAR_FP;
    }
    int x1, y1, x2, y2;
    project(a, &x1, &y1);
    project(b, &x2, &y2);
    dline(x1, y1, x2, y2, color);
}

/* detail step for a whole waypoint span, or 0 if it can't be seen */
static int span_step(int first, camera_t const *cam)
{
    int behind = 0, left = 0, right = 0;
    int32_t nearest = INT32_MAX, margin = 40 * FIX_ONE;
    for(int k = 0; k <= 2; k++) {
        node_t const *n = &nodes[(first + k * SUB / 2) % NODES];
        cpoint_t p = to_camera(n->x_fp, n->y_fp, cam);
        int32_t half = p.f / FOCAL * (CX + 2);
        behind += p.f < NEAR_FP - margin;
        left += p.r < -half - margin;
        right += p.r > half + margin;
        if(p.f < nearest)
            nearest = p.f;
    }
    if(behind == 3 || left == 3 || right == 3)
        return 0;
    nearest /= FIX_ONE;
    return nearest < 130 ? 1 : nearest < 220 ? 2 : nearest < 340 ? 3
        : nearest < 500 ? 6 : 12;
}

static void draw_road(camera_t const *cam)
{
    for(int first = 0; first < NODES; first += SUB) {
        int step = span_step(first, cam);
        if(!step)
            continue;
        cnode_t a = camera_node(first, cam);
        for(int i = first; i < first + SUB; i += step) {
            cnode_t b = camera_node((i + step) % NODES, cam);
            if(a.c.f > 0 || b.c.f > 0) {
                int inner = ROAD_HALF_WIDTH - KERB_WIDTH;
                cpoint_t la = offset(&a, -ROAD_HALF_WIDTH), lb = offset(&b, -ROAD_HALF_WIDTH);
                cpoint_t ra = offset(&a, ROAD_HALF_WIDTH), rb = offset(&b, ROAD_HALF_WIDTH);
                cpoint_t ia = offset(&a, -inner), ib = offset(&b, -inner);
                cpoint_t ja = offset(&a, inner), jb = offset(&b, inner);
                int units = nodes[i].distance_fp / FIX_ONE;
                int kerb = (units / 12) & 1 ? KERB_RED : C_WHITE;
                draw_quad(ia, ja, jb, ib, ROAD);
                draw_quad(la, ia, ib, lb, kerb);
                draw_quad(ja, ra, rb, jb, kerb);
                if(step <= 3) {
                    draw_line(ia, ib, C_WHITE);
                    draw_line(ja, jb, C_WHITE);
                }
                if(step <= 2 && (units & 63) < 28)
                    draw_line(a.c, b.c, C_WHITE);
            }
            a = b;
        }
    }
    for(int gate = 0; gate < GATE_COUNT; gate++) {
        cnode_t n = camera_node(gate_node[gate], cam);
        cpoint_t l = offset(&n, -ROAD_HALF_WIDTH), r = offset(&n, ROAD_HALF_WIDTH);
        cpoint_t a = l;
        for(int s = 1; s <= 8; s++) {
            cpoint_t b = { l.r + (r.r - l.r) * s / 8, l.f + (r.f - l.f) * s / 8 };
            int light = gate == 0 ? C_WHITE : CHECKPOINT;
            int dark = gate == 0 ? KERB_RED : ROAD_DARK;
            draw_line(a, b, s & 1 ? light : dark);
            a = b;
        }
    }
}

static void draw_tree(tree_t const *tree, cpoint_t p)
{
    int cx, base;
    project(p, &cx, &base);
    int h = tree->height * FOCAL * FIX_ONE / p.f;
    if(h < 3)
        return;
    int w = h * SW / SH;
    int x0 = cx - w / 2, y0 = base - h + 1;
    if(x0 >= DWIDTH || x0 + w <= 0 || y0 >= DHEIGHT)
        return;

    /* oval ground shadow */
    int ry = h / 24, rx = w * 2 / 5;
    for(int dy = -ry; dy <= ry; dy++) {
        int half = ry ? rx * (int)isqrt((ry + 1) * (ry + 1) - dy * dy) / (ry + 1) : rx;
        hspan(base + dy, cx - half + w / 12, cx + half + w / 12, TREE_SHADOW);
    }

    int m = 0;
    while(m < MIPS - 1 && (SH >> (m + 1)) >= h)
        m++;
    int sw = SW >> m, sh = SH >> m;
    uint16_t const *art = sprites[tree->style][m];
    int32_t du = (sw << 16) / w, dv = (sh << 16) / h;
    int left = x0 < 0 ? -x0 : 0, top = y0 < 0 ? -y0 : 0;
    int right = x0 + w > DWIDTH ? DWIDTH - x0 : w;
    int bottom = y0 + h > DHEIGHT ? DHEIGHT - y0 : h;
    int32_t u0 = left * du;
    if(tree->mirror) {
        u0 = (sw << 16) - 1 - u0;
        du = -du;
    }
    for(int row = top; row < bottom; row++) {
        uint16_t const *src = art + ((row * dv) >> 16) * sw;
        uint16_t *dst = gint_vram + (y0 + row) * DWIDTH + x0 + left;
        int32_t u = u0;
        for(int n = right - left; n > 0; n--, u += du, dst++) {
            uint16_t c = src[u >> 16];
            if(c != KEY)
                *dst = c;
        }
    }
}

static void draw_trees(camera_t const *cam)
{
    static struct { cpoint_t p; int16_t i; } seen[256];
    int count = 0;
    for(int i = 0; i < tree_count && count < 256; i++) {
        cpoint_t p = to_camera(trees[i].x_fp, trees[i].y_fp, cam);
        if(p.f < NEAR_FP || p.f > TREE_RENDER_DISTANCE * FIX_ONE
            || abs(p.r) > p.f + 16 * FIX_ONE)
            continue;
        int at = count++;
        for(; at > 0 && seen[at - 1].p.f < p.f; at--)
            seen[at] = seen[at - 1];
        seen[at].p = p;
        seen[at].i = i;
    }
    for(int i = 0; i < count; i++)
        draw_tree(&trees[seen[i].i], seen[i].p);
}

/* ---- sky ---- */

static bool init_city(void)
{
    city = malloc(DWIDTH * CITY_ROWS * 2);
    if(!city)
        return false;
    drect(0, 0, DWIDTH - 1, DHEIGHT - 1, SKY);
    for(int i = 0; i < (int)(sizeof skyline / sizeof *skyline); i++) {
        building_t const *b = &skyline[i];
        int l = b->x, r = l + b->width - 1;
        int base = HORIZON + 1, top = base - b->height;
        drect(l, top, r, base, building_colors[b->style % 5]);
        if((b->style & 3) == 0)
            drect(l - 1, top, r + 1, top + 2, C_RGB(9, 15, 25));
        else if((b->style & 3) == 1)
            dline(l + b->width / 2, top - 4, l + b->width / 2, top, C_RGB(12, 18, 27));
        else if((b->style & 3) == 2)
            drect(l + b->width / 4, top - 3, r - b->width / 4, top + 1, C_RGB(10, 16, 27));
        else
            drect(l + 2, top - 2, r - 2, top, C_RGB(8, 14, 24));
        int row = 0;
        for(int wy = top + 4; wy < base - 2; wy += 6, row++) {
            int col = 0;
            for(int wx = l + 3 + (row & 1); wx < r - 2; wx += 6, col++)
                if((row + col + b->style) % 5 != 0)
                    drect(wx, wy, wx + 1, wy + 2, (row + b->style) % 3 == 0
                        ? C_RGB(27, 25, 13) : C_RGB(13, 22, 27));
        }
    }
    memcpy(city, gint_vram + CITY_TOP * DWIDTH, DWIDTH * CITY_ROWS * 2);
    return true;
}

static void draw_cloud(int x, int y)
{
    drect(x + 3, y + 5, x + 28, y + 12, SKY_CLOUD_SHADE);
    drect(x + 8, y + 2, x + 19, y + 10, SKY_CLOUD);
    drect(x + 18, y, x + 31, y + 10, SKY_CLOUD);
    drect(x + 26, y + 4, x + 38, y + 11, SKY_CLOUD);
    drect(x + 6, y + 5, x + 30, y + 8, C_WHITE);
}

static void draw_background(camera_t const *cam, int32_t heading)
{
    fill_span(gint_vram, DWIDTH * HORIZON, SKY);
    fill_span(gint_vram + DWIDTH * HORIZON, DWIDTH * (DHEIGHT - HORIZON), GRASS);
    /* period of 4 screens, so half-speed clouds never jump when it wraps */
    int period = 4 * DWIDTH;
    int scroll = (cam->x / (FIX_ONE * 8) + cam->y / (FIX_ONE * 8)
        + heading * 4 / FIX_ONE * DWIDTH / 360) % period;
    if(scroll < 0)
        scroll += period;
    int clouds = (scroll / 2) % DWIDTH;
    for(int copy = 0; copy < 2; copy++) {
        int base = copy * DWIDTH - clouds;
        draw_cloud(base + 18, 12);
        draw_cloud(base + 138, 27);
        draw_cloud(base + 275, 8);
    }
    int shift = scroll % DWIDTH;
    for(int row = 0; row < CITY_ROWS; row++) {
        uint16_t const *src = city + row * DWIDTH;
        uint16_t *dst = gint_vram + (CITY_TOP + row) * DWIDTH;
        for(int x = 0, u = shift; x < DWIDTH; x++, u++) {
            if(u == DWIDTH)
                u = 0;
            if(src[u] != (uint16_t)SKY)
                dst[x] = src[u];
        }
    }
}

/* ---- driving ---- */

static int32_t node_distance2(int i, int32_t x, int32_t y)
{
    int32_t dx = x - nodes[i].x_fp / FIX_ONE, dy = y - nodes[i].y_fp / FIX_ONE;
    return dx * dx + dy * dy;
}

/* search near the last answer; scan everything only when off the road */
static surface_t find_surface(int32_t x_fp, int32_t y_fp)
{
    int32_t x = x_fp / FIX_ONE, y = y_fp / FIX_ONE;
    int best = nearest_index;
    int32_t best_d = node_distance2(best, x, y);
    for(int k = -SUB * 2; k <= SUB * 2; k++) {
        int i = (nearest_index + k + NODES) % NODES;
        int32_t d = node_distance2(i, x, y);
        if(d < best_d) {
            best = i;
            best_d = d;
        }
    }
    if(best_d > ROAD_HALF_WIDTH * ROAD_HALF_WIDTH)
        for(int i = 0; i < NODES; i++) {
            int32_t d = node_distance2(i, x, y);
            if(d < best_d) {
                best = i;
                best_d = d;
            }
        }
    nearest_index = best;
    node_t const *n = &nodes[best];
    int32_t lateral = abs(((x_fp - n->x_fp) * n->ty - (y_fp - n->y_fp) * n->tx)
        / FIX_ONE);
    if(lateral < (ROAD_HALF_WIDTH - KERB_WIDTH) * FIX_ONE)
        return SURFACE_ASPHALT;
    return lateral <= ROAD_HALF_WIDTH * FIX_ONE ? SURFACE_KERB : SURFACE_GRASS;
}

/* if a lap ended: how much of this frame (0..256) came before the line */
static int update_checkpoints(int32_t px, int32_t py, int32_t x, int32_t y,
    int *next_gate, int *laps)
{
    node_t const *n = &nodes[gate_node[*next_gate]];
    int32_t bx = px - n->x_fp, by = py - n->y_fp;
    int32_t ax = x - n->x_fp, ay = y - n->y_fp;
    int32_t before = (bx * n->tx + by * n->ty) / FIX_ONE;
    int32_t after = (ax * n->tx + ay * n->ty) / FIX_ONE;
    if(before > 0 || after < 0 || before == after)
        return -1;
    int32_t bl = (bx * n->ty - by * n->tx) / FIX_ONE;
    int32_t al = (ax * n->ty - ay * n->tx) / FIX_ONE;
    int32_t at = bl + (int32_t)((int64_t)(al - bl) * -before / (after - before));
    if(abs(at) > (ROAD_HALF_WIDTH + 4) * FIX_ONE)
        return -1;
    int split = -1;
    if(*next_gate == 0) {
        (*laps)++;
        split = (int64_t)-before * 256 / (after - before);
    }
    *next_gate = (*next_gate + 1) % GATE_COUNT;
    return split;
}

static int32_t tree_penetration(int32_t x, int32_t y, int sin_h, int cos_h)
{
    int32_t reach = (CAR_HALF_LENGTH + CAR_HALF_WIDTH + TREE_RADIUS) * FIX_ONE;
    int32_t worst = 0;
    for(int i = 0; i < tree_count; i++) {
        int32_t dx = trees[i].x_fp - x, dy = trees[i].y_fp - y;
        if(abs(dx) > reach || abs(dy) > reach)
            continue;
        int32_t f = (CAR_HALF_LENGTH + TREE_RADIUS) * FIX_ONE
            - abs((dx * sin_h + dy * cos_h) / FIX_ONE);
        int32_t r = (CAR_HALF_WIDTH + TREE_RADIUS) * FIX_ONE
            - abs((dx * cos_h - dy * sin_h) / FIX_ONE);
        if(f > 0 && r > 0 && (f < r ? f : r) > worst)
            worst = f < r ? f : r;
    }
    return worst;
}

static int32_t approach_zero(int32_t v, int32_t by)
{
    return v > by ? v - by : v < -by ? v + by : 0;
}

/* ---- car and HUD ---- */

static void draw_car(void)
{
    drect(141, 211, 255, 221, C_RGB(0, 9, 1));
    drect(149, 190, 174, 215, CAR_DARK);
    drect(222, 190, 247, 215, CAR_DARK);
    drect(153, 193, 170, 199, CAR_METAL);
    drect(226, 193, 243, 199, CAR_METAL);
    static int const body_x[] = { 148, 154, 162, 172, 224, 234, 242, 248, 253, 247, 149, 143 };
    static int const body_y[] = { 214, 194, 183, 174, 174, 183, 194, 214, 218, 221, 221, 218 };
    dpoly(body_x, body_y, 12, CAR_BODY, CAR_DARK);
    drect(157, 197, 239, 208, CAR_BODY_LIGHT);
    static int const glass_x[] = { 174, 183, 213, 222, 229, 167 };
    static int const glass_y[] = { 179, 175, 175, 179, 190, 190 };
    dpoly(glass_x, glass_y, 6, CAR_GLASS, CAR_DARK);
    dline(181, 181, 215, 181, CAR_GLASS_HI);
    dline(171, 187, 225, 187, C_RGB(8, 24, 30));
    drect(145, 204, 251, 208, CAR_DARK);
    drect(139, 202, 257, 204, CAR_METAL);
    drect(147, 200, 249, 202, CAR_BODY);
    drect(155, 211, 180, 216, CAR_LAMP);
    drect(216, 211, 241, 216, CAR_LAMP);
    drect(190, 195, 206, 212, C_RGB(25, 4, 5));
    drect(194, 195, 202, 214, CAR_BODY_LIGHT);
    dline(149, 217, 247, 217, CAR_METAL);
}

static void format_time(char *out, int size, uint32_t ms)
{
    snprintf(out, size, "%d:%02d.%02d", (int)(ms / 60000),
        (int)(ms / 1000 % 60), (int)(ms / 10 % 100));
}

static void draw_times(laptimer_t const *t)
{
    int const ink = C_RGB(2, 8, 13);    /* readable on sky and cloud */
    char now[16], last[16] = "--:--.--", best[16] = "--:--.--";
    format_time(now, sizeof now, t->lap);
    if(t->last)
        format_time(last, sizeof last, t->last);
    if(t->best)
        format_time(best, sizeof best, t->best);
    text(6, 17, ink, &font_s, "TIME %s", now);
    text_right(DWIDTH - 6, 17, ink, &font_s, "BEST %s", best);
    if(t->flash > 0 && t->record)
        text_center(CX, 17, KERB_RED, &font_s, "NEW BEST %s", last);
    else
        text_center(CX, 17, ink, &font_s, "LAST %s", last);
}

static void draw_hud(int speed, int laps, int next_gate, surface_t surface, int fps)
{
    static char const *const names[] = { "ASPHALT", "KERB", "GRASS" };
    int progress = next_gate == 0 ? 4 : next_gate - 1;
    drect(0, HORIZON - 2, DWIDTH - 1, HORIZON - 1, C_RGB(24, 27, 23));
    text(6, 4, C_WHITE, &font_s, "LAP %d  CP %d/4", laps + 1, progress);
    if(fps)
        text_center(CX, 4, C_RGB(2, 8, 13), &font_s, "FPS %d", fps);
    else
        text_center(CX, 4, C_RGB(2, 8, 13), &font_s, "FPS --");
    text_right(DWIDTH - 6, 4, C_WHITE, &font_s, speed < 0 ? "R%02d  %s" : "%3d  %s",
        abs(speed) / FIX_ONE, names[surface]);
}

int main(void)
{
    if(!cg_init())
        return 1;

    init_track();
    trees = malloc(NODES * sizeof *trees);
    if(!trees || !init_sprites() || !init_city()) {
        cg_quit();
        return 1;
    }
    init_tree_row(-1, 9 * FIX_ONE, 0x92d68ca2u);
    init_tree_row(1, 18 * FIX_ONE, 0x4b1d5a37u);

    /* best lap: read once now, written once on the way out */
    laptimer_t timer = { 0 };
    uint32_t stored = 0;
    if(save_read(SAVE_NAME, &stored, sizeof stored) == sizeof stored)
        timer.best = stored;
    else
        stored = 0;

    nearest_index = gate_node[0];
    int32_t car_x = nodes[nearest_index].x_fp;
    int32_t car_y = nodes[nearest_index].y_fp;
    int32_t heading = nodes[nearest_index].heading_fp;
    int32_t cam_heading = heading;
    int32_t speed = 0;
    int next_gate = 1, laps = 0, frames = 0, fps = 0;
    surface_t surface = SURFACE_ASPHALT;
    uint32_t previous_ms = cg_ms(), fps_ms = 0;

    while(true) {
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
        int32_t ms = dt;
        if(key_down(K_BACK))
            break;

        int32_t max_speed = MAX_SPEED, max_reverse = MAX_REVERSE_SPEED;
        int32_t accel = 42 * FIX_ONE, reverse_accel = 28 * FIX_ONE;
        int grip = 100;
        if(surface == SURFACE_GRASS) {
            max_speed = MAX_SPEED * 58 / 100;
            max_reverse = MAX_GRASS_REVERSE_SPEED;
            accel = accel * 42 / 100;
            reverse_accel = reverse_accel * 42 / 100;
            grip = 58;
        }

        if(key_down(K_2) || key_down(K_DOWN)) {
            if(speed > 0)
                speed = approach_zero(speed, 105 * FIX_ONE * ms / 1000);
            else
                speed -= reverse_accel * ms / 1000;
        }
        else if(key_down(K_UP) || key_down(K_8)) {
            if(speed < 0)
                speed = approach_zero(speed, 105 * FIX_ONE * ms / 1000);
            else
                speed += accel * ms / 1000;
        }
        else
            speed = approach_zero(speed, 5 * FIX_ONE * ms / 1000);
        if(speed > max_speed)
            speed = max_speed;
        if(speed < -max_reverse)
            speed = -max_reverse;

        int steer = ((key_down(K_RIGHT) || key_down(K_6)) ? 1 : 0)
            - ((key_down(K_LEFT) || key_down(K_4)) ? 1 : 0);
        if(speed < 0)
            steer = -steer;
        if(steer) {
            int32_t fast = abs(speed);
            int32_t rate = fast ? 52 + fast * 68 / MAX_SPEED : 100;
            heading = wrap_heading(heading
                + steer * (rate * FIX_ONE * ms / 1000) * grip / 100);
            speed = approach_zero(speed, fast * 4 * ms / 100000);
        }

        /* the clock starts when the car first moves */
        if(speed)
            timer.running = true;
        if(timer.running)
            timer.lap += ms;
        timer.flash -= ms;

        int sin_car = sin_q8(heading), cos_car = cos_q8(heading);
        int32_t travel = speed * ms / 1000;
        int32_t px = car_x, py = car_y;
        car_x += sin_car * travel / FIX_ONE;
        car_y += cos_car * travel / FIX_ONE;

        /* trees: block moves that go further in; stop if still touching */
        int32_t depth = tree_penetration(car_x, car_y, sin_car, cos_car);
        if(depth > 0) {
            if(depth > tree_penetration(px, py, sin_car, cos_car)) {
                car_x = px;
                car_y = py;
                speed = 0;
            }
            else if(speed > 0)
                speed = 0;
        }
        surface = find_surface(car_x, car_y);
        int split = update_checkpoints(px, py, car_x, car_y, &next_gate, &laps);
        if(split >= 0) {
            uint32_t over = ms * (256 - split) / 256;   /* belongs to the new lap */
            timer.last = timer.lap - over;
            timer.lap = over;
            timer.record = !timer.best || timer.last < timer.best;
            if(timer.record)
                timer.best = timer.last;
            timer.flash = FLASH_MS;
        }

        int32_t turn = wrap_heading(heading - cam_heading + 180 * FIX_ONE)
            - 180 * FIX_ONE;
        cam_heading = wrap_heading(cam_heading + turn * ms / CAMERA_FOLLOW_MS);
        camera_t cam;
        cam.sin = sin_q8(cam_heading);
        cam.cos = cos_q8(cam_heading);
        cam.x = car_x - cam.sin * CAMERA_TRAIL;
        cam.y = car_y - cam.cos * CAMERA_TRAIL;

        draw_background(&cam, cam_heading);
        draw_road(&cam);
        draw_trees(&cam);
        draw_car();
        draw_hud(speed, laps, next_gate, surface, fps);
        draw_times(&timer);
        dupdate();

        /* cap the frame rate without adding a fixed delay to slow frames */
        uint32_t spent = cg_ms() - now;
        cg_sleep_ms(spent < FRAME_MS - 1 ? FRAME_MS - spent : 1);
    }

    if(timer.best != stored)
        save_write(SAVE_NAME, &timer.best, sizeof timer.best);
    cg_quit();
    return 0;
}
