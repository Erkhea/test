#include "renderer.h"
#include "track.h"

#include "cg.h"

#include <stdio.h>
#include <stdlib.h>

#define CX (DWIDTH / 2)
#define SW 104
#define SH 128
#define STYLES SPRITE_STYLES
#define SMALL_W 32
#define SMALL_H 24
#define SAND C_RGB(30, 26, 17)
#define MIPS 4
#define KEY 0xf81f
#define CAR_MODEL_GROUND_Y 222
#define CAR_SCALE_FP 112     /* on-screen car size, about 62 px wide */
#define GRASS C_RGB(1, 23, 3)
#define ROAD C_RGB(8, 8, 9)
#define ROAD_DARK C_RGB(7, 7, 8)
#define KERB_RED C_RGB(29, 3, 3)
#define CHECKPOINT C_RGB(31, 23, 4)
#define CAR_DARK C_RGB(3, 4, 6)
#define CAR_BODY C_RGB(28, 3, 4)
#define CAR_BODY_LIGHT C_RGB(31, 7, 5)
#define CAR_BODY_SHADE C_RGB(17, 1, 2)
#define CAR_BODY_GLEAM C_RGB(31, 12, 9)
#define CAR_METAL C_RGB(18, 20, 22)
#define CAR_COCKPIT     C_RGB(1, 1, 2)
#define CAR_SEAT        C_RGB(9, 3, 4)
#define CAR_LAMP C_RGB(31, 24, 8)
#define CAR_TIRE        C_RGB(1, 1, 2)
#define CAR_TIRE_SIDE   C_RGB(8, 9, 10)
#define CAR_FASCIA      C_RGB(2, 3, 4)
#define CAR_PLATE       C_RGB(26, 27, 24)
#define CAR_PLATE_INK   C_RGB(2, 3, 4)
#define CAR_TAIL_LAMP   C_RGB(31, 3, 3)
#define CAR_GLASS       C_RGB(8, 14, 18)
#define CAR_GLASS_EDGE  C_RGB(13, 20, 23)
#define CAR_GLASS_GLEAM C_RGB(18, 24, 27)
#define CAR_HAIR        C_RGB(2, 2, 3)
#define CAR_HAIR_GLEAM  C_RGB(13, 8, 5)
#define TREE_SHADOW C_RGB(0, 15, 2)
#define MENU_NIGHT_GROUND C_RGB(1, 13, 7)

typedef struct { int32_t r, f; } cpoint_t;
typedef struct { cpoint_t c; int32_t nr, nf; } cnode_t;

static uint16_t const leaf_tones[TREE_STYLE_COUNT][5] = {
    { C_RGB(1,7,2), C_RGB(2,12,3), C_RGB(4,18,3), C_RGB(8,24,4), C_RGB(15,29,7) },
    { C_RGB(0,5,4), C_RGB(1,9,7), C_RGB(2,14,9), C_RGB(5,19,11), C_RGB(10,24,14) },
    { C_RGB(4,7,1), C_RGB(8,13,2), C_RGB(13,19,2), C_RGB(20,24,3), C_RGB(27,29,9) },
};

static uint16_t const trunk_tones[3] = {
    C_RGB(8, 4, 2), C_RGB(15, 8, 3), C_RGB(23, 14, 6),
};

/* first and one-past-last opaque column of a sprite row, as 16-bit fractions */
typedef struct { uint32_t lo, hi; } extent_t;

static uint16_t *sprites[STYLES][MIPS];
static extent_t *extents[STYLES][MIPS];
static node_t const *nodes;
static int const *gate_node;
static tree_t const *trees;
static int tree_count;
static int32_t camera_vertical_fp;
static int camera_focal_px;
static int camera_horizon_y;
static int32_t view_bank;
static int horizon_lock;    /* keeps the horizon still as the FOV changes */
static int car_skew;
static int car_vertical_shift;
static int car_scale_fp;
static int car_body_scale_fp;
static vehicle_effects_t const *car_effects;
static bool car_body_active;

static uint32_t noise(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h >> 16;
}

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

#define TONE_W (SW + 4)
#define TONE_H (SH + 2)
#define TONE(x, y) tones[(y) * TONE_W + (x) + 2]

static void paint_tree(int style, uint16_t *out, int8_t *tones)
{
    /* work out each leaf tone once, instead of up to four times */
    for(int y = 0; y < TONE_H; y++)
        for(int x = -2; x < SW + 2; x++)
            TONE(x, y) = leaf_tone(style, x, y);
    int trunk_top = style == 1 ? 100 : 74;
    for(int y = 0; y < SH; y++) {
        for(int x = 0; x < SW; x++) {
            uint16_t color = KEY;
            int tone = TONE(x, y);
            if(tone >= 0) {
                if(TONE(x - 2, y) < 0 || TONE(x + 2, y) < 0 || TONE(x, y + 2) < 0)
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

/* bushes, flower patches and grass tufts are small 32 x 24 pictures */
static void paint_small(int style, uint16_t *out)
{
    for(int y = 0; y < SMALL_H; y++) {
        for(int x = 0; x < SMALL_W; x++) {
            uint16_t color = KEY;
            if(style == STYLE_BUSH) {
                static int8_t const blob[][3] = {
                    { 9, 16, 8 }, { 17, 11, 10 }, { 24, 17, 8 }, { 15, 19, 7 },
                };
                for(int i = 0; i < 4; i++) {
                    int dx = x - blob[i][0], dy = y - blob[i][1], r = blob[i][2];
                    if(dx * dx + dy * dy <= r * r - (int)(noise(x, y) % 12)) {
                        int light = -dx - 2 * dy + (int)(noise(x / 2, y / 2) % 9) - 4;
                        color = leaf_tones[0][light > 7 ? 3 : light > -3 ? 2 : 1];
                    }
                }
            }
            else {
                /* blades of grass, taller in the middle of the clump */
                int blade = x / 3, top = 6 + (int)(noise(blade, style) % 9)
                    + abs(x - SMALL_W / 2) / 3;
                if(x % 3 == 1 && y >= top)
                    color = y < top + 5 ? C_RGB(12,27,4) : C_RGB(3,15,2);
                else if(x % 3 != 1 && y >= top + 9)
                    color = C_RGB(2,17,3);
                if(style == STYLE_FLOWERS) {
                    static int8_t const bloom[][2] = {
                        { 5, 10 }, { 12, 5 }, { 19, 12 }, { 26, 7 }, { 15, 17 },
                    };
                    static uint16_t const petal[] = { C_RGB(31,9,19),
                        C_RGB(31,29,6), C_WHITE, C_RGB(31,12,4), C_RGB(21,10,30) };
                    for(int i = 0; i < 5; i++) {
                        int d = abs(x - bloom[i][0]) + abs(y - bloom[i][1]);
                        if(d <= 3)
                            color = d < 2 ? C_RGB(31,26,3) : petal[i];
                    }
                }
            }
            out[y * SMALL_W + x] = color;
        }
    }
}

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

static void find_extents(uint16_t const *art, extent_t *out, int w, int h)
{
    for(int y = 0; y < h; y++, art += w) {
        int lo = 0, hi = w;
        while(lo < w && art[lo] == KEY)
            lo++;
        while(hi > lo && art[hi - 1] == KEY)
            hi--;
        out[y] = (extent_t){ (lo << 16) / w, (hi << 16) / w };
    }
}

static bool init_sprites(void)
{
    int8_t *tones = malloc(TONE_W * TONE_H);
    if(!tones)
        return false;
    bool ok = true;
    for(int s = 0; s < STYLES && ok; s++) {
        for(int m = 0; m < MIPS; m++) {
            int w = s < TREE_STYLE_COUNT ? SW : SMALL_W;
            int h = s < TREE_STYLE_COUNT ? SH : SMALL_H;
            sprites[s][m] = malloc((w >> m) * (h >> m) * 2);
            extents[s][m] = malloc((h >> m) * sizeof **extents[s]);
            if(!sprites[s][m] || !extents[s][m]) {
                ok = false;
                break;
            }
            if(m)
                shrink(sprites[s][m - 1], sprites[s][m],
                    w >> (m - 1), h >> (m - 1));
            else if(s < TREE_STYLE_COUNT)
                paint_tree(s, sprites[s][0], tones);
            else
                paint_small(s, sprites[s][0]);
            find_extents(sprites[s][m], extents[s][m], w >> m, h >> m);
        }
    }
    free(tones);
    return ok;
}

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

static int focal_for_fov(int32_t fov_fp)
{
    /* Focal lengths at 65, 70, ... 100 degrees for the 396-pixel display. */
    static int const focal_px[] = { 311, 283, 258, 236, 216, 198, 181, 166 };
    int32_t offset_fp = fov_fp - 65 * FIX_ONE;
    int index = offset_fp / (5 * FIX_ONE);
    int32_t fraction_fp = offset_fp % (5 * FIX_ONE);
    if(index < 0)
        return focal_px[0];
    if(index >= (int)(sizeof focal_px / sizeof *focal_px) - 1)
        return focal_px[sizeof focal_px / sizeof *focal_px - 1];
    return focal_px[index] + (focal_px[index + 1] - focal_px[index])
        * fraction_fp / (5 * FIX_ONE);
}

static int32_t camera_depth(cpoint_t p, int32_t object_height_fp)
{
    int32_t height = CAMERA_HEIGHT_FP - object_height_fp;
    return (p.f * CAMERA_PITCH_COS_Q8 + height * CAMERA_PITCH_SIN_Q8) / FIX_ONE;
}

static int32_t camera_vertical(cpoint_t p, int32_t object_height_fp)
{
    int32_t height = CAMERA_HEIGHT_FP - object_height_fp;
    return (height * CAMERA_PITCH_COS_Q8 - p.f * CAMERA_PITCH_SIN_Q8) / FIX_ONE;
}

/* how far the banked view moves a screen column up or down */
static int bank_shift(int x)
{
    return (int)(((int64_t)(x - CX) * view_bank) >> 16);
}

static void project_height(cpoint_t p, int32_t object_height_fp, int *x, int *y)
{
    int32_t depth = camera_depth(p, object_height_fp);
    int32_t vertical = camera_vertical(p, object_height_fp);
    *x = CX + p.r * camera_focal_px / depth;
    *y = DHEIGHT / 2 + camera_focal_px * vertical / depth
        + camera_vertical_fp / FIX_ONE - CAMERA_FRAME_Y + bank_shift(*x)
        + horizon_lock;
}

static void project(cpoint_t p, int *x, int *y)
{
    project_height(p, 0, x, y);
}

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

static int span_step(int first, camera_t const *cam)
{
    int behind = 0, left = 0, right = 0;
    int32_t nearest = INT32_MAX, margin = 40 * FIX_ONE;
    for(int k = 0; k <= 2; k++) {
        node_t const *n = &nodes[(first + k * TRACK_SUBDIVISIONS / 2) % TRACK_NODE_COUNT];
        cpoint_t p = to_camera(n->x_fp, n->y_fp, cam);
        int32_t half = p.f / camera_focal_px * (CX + 2);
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

/* road edge points across one node: left, inner left, inner right, right */
typedef struct { cpoint_t p; int x, y; } point_t;
typedef struct { cnode_t n; point_t e[4]; } edge_t;

static void edge_node(edge_t *out, int i, camera_t const *cam)
{
    static int const across[4] = { -ROAD_HALF_WIDTH,
        -(ROAD_HALF_WIDTH - KERB_WIDTH), ROAD_HALF_WIDTH - KERB_WIDTH,
        ROAD_HALF_WIDTH };
    out->n = camera_node(i, cam);
    for(int k = 0; k < 4; k++) {
        point_t *q = &out->e[k];
        q->p = offset(&out->n, across[k]);
        if(q->p.f >= NEAR_FP)
            project(q->p, &q->x, &q->y);
    }
}

static void edge_quad(point_t const *a, point_t const *b, point_t const *c,
    point_t const *d, int color)
{
    if(a->p.f < NEAR_FP || b->p.f < NEAR_FP
        || c->p.f < NEAR_FP || d->p.f < NEAR_FP) {
        draw_quad(a->p, b->p, c->p, d->p, color);   /* needs clipping */
        return;
    }
    int const x[4] = { a->x, b->x, c->x, d->x };
    int const y[4] = { a->y, b->y, c->y, d->y };
    fill_convex(x, y, 4, color);
}

static void edge_line(point_t const *a, point_t const *b, int color)
{
    if(a->p.f >= NEAR_FP && b->p.f >= NEAR_FP)
        dline(a->x, a->y, b->x, b->y, color);
    else
        draw_line(a->p, b->p, color);
}

static void draw_road(camera_t const *cam)
{
    for(int first = 0; first < TRACK_NODE_COUNT; first += TRACK_SUBDIVISIONS) {
        int step = span_step(first, cam);
        if(!step)
            continue;
        edge_t ends[2];
        edge_t *a = &ends[0], *b = &ends[1];
        edge_node(a, first, cam);
        for(int i = first; i < first + TRACK_SUBDIVISIONS; i += step) {
            edge_node(b, (i + step) % TRACK_NODE_COUNT, cam);
            if(a->n.c.f > 0 || b->n.c.f > 0) {
                int units = nodes[i].distance_fp / FIX_ONE;
                int kerb = (units / 12) & 1 ? KERB_RED : C_WHITE;
                edge_quad(&a->e[1], &a->e[2], &b->e[2], &b->e[1], ROAD);
                edge_quad(&a->e[0], &a->e[1], &b->e[1], &b->e[0], kerb);
                edge_quad(&a->e[2], &a->e[3], &b->e[3], &b->e[2], kerb);
                if(step <= 3) {
                    edge_line(&a->e[1], &b->e[1], C_WHITE);
                    edge_line(&a->e[2], &b->e[2], C_WHITE);
                }
                if(step <= 2 && (units & 63) < 28)
                    draw_line(a->n.c, b->n.c, C_WHITE);
            }
            edge_t *swap = a;
            a = b;
            b = swap;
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
    int cx, base, top_x, top;
    project(p, &cx, &base);
    project_height(p, tree->height * FIX_ONE, &top_x, &top);
    int h = base - top;
    if(h < 3)
        return;
    int full_w = tree->style < TREE_STYLE_COUNT ? SW : SMALL_W;
    int full_h = tree->style < TREE_STYLE_COUNT ? SH : SMALL_H;
    int w = h * full_w / full_h;
    int sprite_cx = (cx + top_x) / 2;
    int x0 = sprite_cx - w / 2, y0 = top + 1;
    if(x0 >= DWIDTH || x0 + w <= 0 || y0 >= DHEIGHT)
        return;

    /* oval ground shadow */
    int ry = h / 24, rx = w * 2 / 5;
    for(int dy = -ry; tree->style <= STYLE_BUSH && dy <= ry; dy++) {
        int half = ry ? rx * (int)track_isqrt((ry + 1) * (ry + 1) - dy * dy) / (ry + 1) : rx;
        hspan(base + dy, cx - half + w / 12, cx + half + w / 12, TREE_SHADOW);
    }

    int m = 0;
    while(m < MIPS - 1 && (full_h >> (m + 1)) >= h)
        m++;
    int sw = full_w >> m, sh = full_h >> m;
    uint16_t const *art = sprites[tree->style][m];
    int32_t du = (sw << 16) / w, dv = (sh << 16) / h;
    int left = x0 < 0 ? -x0 : 0, top_clip = y0 < 0 ? -y0 : 0;
    int right = x0 + w > DWIDTH ? DWIDTH - x0 : w;
    int bottom = y0 + h > DHEIGHT ? DHEIGHT - y0 : h;
    int32_t u0 = left * du;
    if(tree->mirror) {
        u0 = (sw << 16) - 1 - u0;
        du = -du;
    }
    extent_t const *extent = extents[tree->style][m];
    for(int row = top_clip; row < bottom; row++) {
        int v = (row * dv) >> 16;
        extent_t e = extent[v];
        if(e.lo == e.hi)
            continue;
        /* skip the transparent margins; 2 px of slack covers rounding */
        int from = (int)(((tree->mirror ? 65536 - e.hi : e.lo) * w) >> 16) - 2;
        int to = (int)(((tree->mirror ? 65536 - e.lo : e.hi) * w) >> 16) + 2;
        if(from < left)
            from = left;
        if(to > right)
            to = right;
        uint16_t const *src = art + v * sw;
        uint16_t *dst = gint_vram + (y0 + row) * DWIDTH + x0 + from;
        int32_t u = u0 + (from - left) * du;
        for(int n = to - from; n > 0; n--, u += du, dst++) {
            uint16_t c = src[u >> 16];
            if(c != KEY)
                *dst = c;
        }
    }
}

static void draw_car(vehicle_effects_t const *effects, int vertical_shift);

static void draw_trees(camera_t const *cam, int32_t car_depth,
    vehicle_effects_t const *effects, int vertical_shift)
{
    static struct { cpoint_t p; int16_t i; } seen[320];
    /* small things are only worth drawing close up */
    static int16_t const reach[SPRITE_STYLES] = { TREE_RENDER_DISTANCE,
        TREE_RENDER_DISTANCE, TREE_RENDER_DISTANCE, 420, 260, 260 };
    int count = 0;
    for(int i = 0; i < tree_count && count < 320; i++) {
        cpoint_t p = to_camera(trees[i].x_fp, trees[i].y_fp, cam);
        if(p.f < NEAR_FP || p.f > reach[trees[i].style] * FIX_ONE
            || abs(p.r) > p.f + 16 * FIX_ONE)
            continue;
        int at = count++;
        for(; at > 0 && seen[at - 1].p.f < p.f; at--)
            seen[at] = seen[at - 1];
        seen[at].p = p;
        seen[at].i = i;
    }
    bool car_drawn = false;
    for(int i = 0; i < count; i++) {
        if(!car_drawn && seen[i].p.f <= car_depth) {
            draw_car(effects, vertical_shift);
            car_drawn = true;
        }
        draw_tree(&trees[seen[i].i], seen[i].p);
    }
    if(!car_drawn)
        draw_car(effects, vertical_shift);
}

static void draw_menu_pine(int x, int base, int height, int half_width,
    int color, int branch_color)
{
    int top = base - height;
    int px[] = { x, x - half_width, x + half_width };
    int py[] = { top, base, base };
    dpoly(px, py, 3, color, color);

    for(int tier = 0; tier < 3; tier++) {
        int tier_top = top + height * tier / 4;
        int tier_base = top + height * (tier + 2) / 4;
        int tier_half = half_width * (tier + 2) / 4;
        int bx[] = { x, x - tier_half, x + tier_half };
        int by[] = { tier_top, tier_base, tier_base };
        dpoly(bx, by, 3, branch_color, branch_color);
    }
}

static void draw_menu_sky_and_forest(int horizon)
{
    static int const sky_colors[] = {
        C_RGB(2, 5, 16), C_RGB(3, 8, 22), C_RGB(5, 12, 27),
        C_RGB(8, 17, 29), C_RGB(12, 19, 28),
    };
    static int const star_x[] = {
        15, 41, 79, 119, 158, 194, 237, 278, 324, 370,
        28, 99, 145, 216, 265, 348, 384,
    };
    static int const star_y[] = {
        12, 32, 18, 42, 10, 28, 15, 39, 20, 33,
        52, 25, 55, 45, 50, 11, 58,
    };
    for(int band = 0; band < 5; band++) {
        int y0 = horizon * band / 5;
        int y1 = horizon * (band + 1) / 5 - 1;
        if(y1 >= y0)
            drect(0, y0, DWIDTH - 1, y1, sky_colors[band]);
    }
    fill_span(gint_vram + DWIDTH * horizon,
        DWIDTH * (DHEIGHT - horizon), MENU_NIGHT_GROUND);

    for(int i = 0; i < (int)(sizeof star_x / sizeof *star_x); i++) {
        if(star_y[i] < horizon - 5)
            dpixel(star_x[i], star_y[i], C_RGB(19, 23, 29));
    }

    for(int x = -8, i = 0; x < DWIDTH + 8; x += 18, i++) {
        int height = 13 + (i * 7 % 9);
        draw_menu_pine(x, horizon + 3, height, 3 + height / 4,
            C_RGB(4, 8, 19), C_RGB(7, 13, 25));
    }
    for(int x = -16, i = 0; x < DWIDTH + 16; x += 34, i++) {
        int height = 24 + (i * 11 % 13);
        draw_menu_pine(x, horizon + 6, height, 6 + height / 4,
            C_RGB(1, 8, 12), C_RGB(2, 12, 16));
    }
    drect(0, horizon + 2, DWIDTH - 1, horizon + 3, C_RGB(11, 20, 27));
}

/* ---- sunset sky, sea and clouds ---- */
#define SUN_HEADING (270 * FIX_ONE)     /* the car starts facing it */

/* screen column of something far away in the given direction */
static int far_x(int32_t direction, int32_t heading)
{
    int32_t diff = track_wrap_heading(direction - heading + 180 * FIX_ONE)
        - 180 * FIX_ONE;
    return CX + diff * 4 / FIX_ONE;
}

static uint16_t interpolate_sunset_sky_color(int distance)
{
    static struct {
        uint8_t above, red, green, blue;
    } const stops[] = {
        { 3, 31, 27, 14 }, { 8, 31, 22, 9 }, { 14, 31, 17, 8 },
        { 21, 30, 13, 9 }, { 29, 27, 10, 11 }, { 38, 22, 8, 13 },
        { 48, 17, 7, 14 }, { 60, 12, 6, 14 }, { 255, 8, 5, 12 },
    };
    int stop_count = (int)(sizeof stops / sizeof *stops);
    if(distance <= stops[0].above)
        return C_RGB(stops[0].red, stops[0].green, stops[0].blue);

    for(int i = 1; i < stop_count; i++) {
        if(distance <= stops[i].above) {
            int start = stops[i - 1].above;
            int range = stops[i].above - start;
            int offset = distance - start;
            int red = stops[i - 1].red
                + (stops[i].red - stops[i - 1].red) * offset / range;
            int green = stops[i - 1].green
                + (stops[i].green - stops[i - 1].green) * offset / range;
            int blue = stops[i - 1].blue
                + (stops[i].blue - stops[i - 1].blue) * offset / range;
            return C_RGB(red, green, blue);
        }
    }
    return C_RGB(stops[stop_count - 1].red, stops[stop_count - 1].green,
        stops[stop_count - 1].blue);
}

static uint16_t sunset_sky_color(int distance)
{
    static uint16_t colors[DHEIGHT + 1];
    static bool initialized;
    if(!initialized) {
        for(int d = 0; d <= DHEIGHT; d++)
            colors[d] = interpolate_sunset_sky_color(d);
        initialized = true;
    }
    return colors[distance];
}

static void draw_cloud_ellipse(int x, int y, int rx, int ry, uint16_t color)
{
    for(int dy = -ry; dy <= ry; dy++) {
        int half = rx * track_isqrt(ry * ry - dy * dy) / ry;
        hspan(y + dy, x - half, x + half, color);
    }
}

static void draw_sky_and_sea(int horizon)
{
    int step = view_bank ? 33 : DWIDTH;
    for(int x = 0; x < DWIDTH; x += step) {
        int x2 = (x + step < DWIDTH ? x + step : DWIDTH) - 1;
        int line = horizon + bank_shift((x + x2) / 2);
        line = line < 0 ? 0 : line > DHEIGHT ? DHEIGHT : line;
        for(int y = 0; y < line; y++)
            hspan(y, x, x2, sunset_sky_color(line - y));
        for(int y = line; y < DHEIGHT; y++)
            hspan(y, x, x2, y < line + 3 ? C_RGB(27,14,12)
                : y < line + 10 ? C_RGB(10,10,17) : C_RGB(4,11,18));
    }
}

static void draw_sunset(int horizon, int32_t heading)
{
    draw_sky_and_sea(horizon);

    /* Continue the sky's sunset palette smoothly through the sun. */
    int sx = far_x(SUN_HEADING, heading), sy = horizon + bank_shift(sx) - 8;
    for(int dy = -24; dy <= 7; dy++) {
        int half = track_isqrt(24 * 24 - dy * dy);
        int distance = 3 + (dy + 24) * 15 / 31;
        hspan(sy + dy, sx - half, sx + half, sunset_sky_color(distance));
    }
    for(int i = 0; i < 6; i++) {    /* glitter on the water */
        int half = 22 - i * 3;
        hspan(sy + 10 + i * 4, sx - half + (i & 1) * 5, sx + half - (i & 1) * 3,
            C_RGB(31,20,9));
    }

    /* direction in degrees, height above horizon, cloud width */
    static int16_t const clouds[][3] = {
        { 8, 52, 70 }, { 47, 31, 48 }, { 96, 60, 84 }, { 150, 40, 56 },
        { 205, 56, 66 }, { 244, 27, 52 }, { 286, 46, 90 }, { 327, 22, 40 },
    };
    for(int i = 0; i < 8; i++) {
        int x = far_x(clouds[i][0] * FIX_ONE, heading), w = clouds[i][2];
        int y = horizon + bank_shift(x) - clouds[i][1];
        int ry = 3 + w / 18;
        draw_cloud_ellipse(x, y + 2, w / 2 + 2, ry, C_RGB(27,24,22));
        draw_cloud_ellipse(x, y, w / 2, ry, C_RGB(31,29,26));
        draw_cloud_ellipse(x - w / 4, y - 2, w / 7, ry + 2, C_RGB(31,31,29));
        draw_cloud_ellipse(x + w / 5, y - 2, w / 6, ry + 2, C_RGB(31,31,29));
    }
}

/* cuts a convex shape down to the side of a line where a*f + b*r + c >= 0 */
static int clip_side(cpoint_t const *in, int n, cpoint_t *out,
    int a, int b, int32_t c)
{
    int count = 0;
    for(int i = 0; i < n; i++) {
        cpoint_t p = in[i], q = in[(i + 1) % n];
        int32_t dp = a * p.f + b * p.r + c, dq = a * q.f + b * q.r + c;
        if(dp >= 0)
            out[count++] = p;
        if((dp >= 0) != (dq >= 0))
            out[count++] = (cpoint_t){
                p.r + (int32_t)((int64_t)(q.r - p.r) * dp / (dp - dq)),
                p.f + (int32_t)((int64_t)(q.f - p.f) * dp / (dp - dq)) };
    }
    return count;
}

static void draw_island(camera_t const *cam)
{
    for(int which = 0; which < 2; which++) {
        int n;
        track_point_t const *shape = track_coast(which, &n);
        cpoint_t first[24], second[24];
        for(int i = 0; i < n; i++)
            first[i] = to_camera(shape[i].x * FIX_ONE, shape[i].y * FIX_ONE, cam);
        n = clip_side(first, n, second, 1, 0, -NEAR_FP);
        n = clip_side(second, n, first, 2, -1, 64 * FIX_ONE);
        n = clip_side(first, n, second, 2, 1, 64 * FIX_ONE);
        if(n < 3)
            continue;
        int x[24], y[24];
        for(int i = 0; i < n; i++)
            project(second[i], &x[i], &y[i]);
        fill_convex(x, y, n, which ? GRASS : SAND);
    }
}

static void draw_background(int32_t heading,
    int vertical_shift, bool menu_background)
{
    int horizon = camera_horizon_y + vertical_shift - CAMERA_FRAME_Y;
    if(horizon < 0)
        horizon = 0;
    if(horizon >= DHEIGHT)
        horizon = DHEIGHT - 1;
    if(menu_background) {
        draw_menu_sky_and_forest(horizon);
        return;
    }
    draw_sunset(horizon, heading);
}

static int car_x(int x)
{
    return CX + (x - CX) * car_scale_fp / FIX_ONE;
}

/* like car_x, but the nose swings out when the car points off the view */
static int car_px(int x, int y)
{
    return car_x(x) + (212 - y) * car_skew / FIX_ONE * car_scale_fp / FIX_ONE;
}

static int car_y(int x, int y)
{
    int scale_fp = car_body_active ? car_body_scale_fp : car_scale_fp;
    int shifted = CAR_MODEL_GROUND_Y
        + (y - CAR_MODEL_GROUND_Y) * scale_fp / FIX_ONE
        + car_vertical_shift;
    if(car_body_active) {
        shifted += car_effects->suspension_fp / FIX_ONE;
        shifted += (shifted - 202) * car_effects->pitch_fp / (24 * FIX_ONE);
        shifted -= (car_x(x) - CX) * car_effects->lean_fp / (30 * FIX_ONE);
    }
    return shifted - CAMERA_FRAME_Y;
}

static void car_line(int x1, int y1, int x2, int y2, int color)
{
    dline(car_px(x1, y1), car_y(x1, y1), car_px(x2, y2), car_y(x2, y2), color);
}

static void car_rect(int x1, int y1, int x2, int y2, int color)
{
    int x[] = { car_px(x1, y1), car_px(x2, y1), car_px(x2, y2), car_px(x1, y2) };
    int y[] = { car_y(x1, y1), car_y(x2, y1),
        car_y(x2, y2), car_y(x1, y2) };
    dpoly(x, y, 4, color, color);
}

static void car_poly(int const *x, int const *y, int n, int fill, int border)
{
    int scaled_x[18];
    int shifted_y[18];
    for(int i = 0; i < n; i++)
        scaled_x[i] = car_px(x[i], y[i]);
    for(int i = 0; i < n; i++)
        shifted_y[i] = car_y(x[i], y[i]);
    dpoly(scaled_x, shifted_y, n, fill, border);
}

static void draw_car(vehicle_effects_t const *effects, int vertical_shift)
{
    static int const shadow_x[] = { 134, 145, 251, 262, 257, 249, 147, 139 };
    static int const shadow_y[] = { 212, 207, 207, 212, 220, 222, 222, 219 };
    static int const tire_lx[] = { 122, 128, 141, 148, 147, 140, 127, 122 };
    static int const tire_rx[] = { 274, 268, 255, 248, 249, 256, 269, 274 };
    static int const tire_y[] = { 198, 192, 194, 202, 214, 220, 218, 209 };
    static int const body_x[] = {
        129, 138, 153, 165, 173, 223, 231, 243, 258,
        267, 269, 269, 265, 255, 141, 132, 127, 127,
    };
    static int const body_y[] = {
        203, 185, 176, 168, 157, 157, 168, 176, 185,
        195, 203, 210, 216, 221, 221, 217, 210, 203,
    };
    static int const body_inner_x[] = {
        136, 138, 151, 165, 173, 223, 231, 245, 258, 260,
        252, 250, 146, 138,
    };
    static int const body_inner_y[] = {
        205, 197, 187, 177, 164, 164, 177, 187, 197, 205,
        213, 216, 216, 212,
    };
    static int const cockpit_x[] = { 159, 164, 232, 237, 244, 238, 158, 152 };
    static int const cockpit_y[] = { 174, 157, 157, 174, 176, 180, 180, 176 };
    static int const cabin_x[] = { 163, 168, 228, 233, 237, 233, 163, 158 };
    static int const cabin_y[] = { 173, 160, 160, 173, 175, 177, 177, 175 };
    static int const windshield_x[] = { 167, 170, 226, 229, 226, 170 };
    static int const windshield_y[] = { 158, 157, 157, 159, 163, 163 };
    static int const left_seat_x[] = { 165, 167, 174, 184, 190, 188, 166 };
    static int const left_seat_y[] = { 174, 166, 162, 163, 170, 176, 176 };
    static int const right_seat_x[] = { 206, 212, 222, 230, 232, 228, 205 };
    static int const right_seat_y[] = { 170, 163, 162, 166, 174, 176, 176 };
    static int const left_head_x[] = { 173, 174, 177, 183, 187, 186, 182, 175, 171 };
    static int const left_head_y[] = { 165, 160, 157, 157, 161, 166, 169, 169, 166 };
    static int const deck_x[] = { 151, 245, 261, 255, 141, 135 };
    static int const deck_y[] = { 175, 175, 192, 195, 195, 192 };
    static int const deck_highlight_x[] = { 163, 231, 248, 146 };
    static int const deck_highlight_y[] = { 179, 179, 190, 190 };
    static int const fascia_x[] = { 134, 262, 268, 265, 259, 137, 131, 128 };
    static int const fascia_y[] = { 192, 192, 201, 210, 213, 213, 210, 201 };
    static int const bumper_x[] = { 131, 267, 264, 257, 139, 132, 127 };
    static int const bumper_y[] = { 209, 209, 216, 221, 221, 218, 215 };
    static int const badge_x[] = { 197, 199, 201, 199, 197, 194, 190, 186 };
    static int const badge_y[] = { 195, 197, 199, 201, 199, 199, 198, 198 };

    car_vertical_shift = vertical_shift;
    car_effects = effects;
    car_body_active = false;
    car_poly(shadow_x, shadow_y, 8, C_RGB(0, 9, 1), C_RGB(0, 9, 1));
    car_poly(tire_lx, tire_y, 8, CAR_TIRE, CAR_DARK);
    car_poly(tire_rx, tire_y, 8, CAR_TIRE, CAR_DARK);
    car_line(127, 204, 132, 216, CAR_TIRE_SIDE);
    car_line(269, 204, 264, 216, CAR_TIRE_SIDE);

    car_body_active = true;
    car_poly(body_x, body_y, 18, CAR_BODY_SHADE, CAR_DARK);
    car_poly(body_inner_x, body_inner_y, 14, CAR_BODY, CAR_BODY_SHADE);
    car_poly(cockpit_x, cockpit_y, 8, CAR_BODY_SHADE, CAR_BODY_SHADE);
    car_poly(cabin_x, cabin_y, 8, CAR_COCKPIT, CAR_COCKPIT);
    car_poly(windshield_x, windshield_y, 6, CAR_GLASS, CAR_GLASS_EDGE);
    car_line(173, 158, 187, 158, CAR_GLASS_GLEAM);
    car_line(206, 159, 221, 159, CAR_GLASS_GLEAM);
    car_line(177, 161, 188, 161, CAR_COCKPIT);
    car_line(207, 162, 218, 162, CAR_COCKPIT);
    car_poly(left_seat_x, left_seat_y, 7, CAR_SEAT, CAR_DARK);
    car_poly(right_seat_x, right_seat_y, 7, CAR_SEAT, CAR_DARK);
    car_poly(left_head_x, left_head_y, 9, CAR_HAIR, CAR_HAIR);
    car_line(175, 160, 181, 158, CAR_HAIR_GLEAM);
    car_line(159, 174, 153, 179, CAR_BODY_LIGHT);
    car_line(237, 174, 243, 179, CAR_BODY_LIGHT);

    car_poly(deck_x, deck_y, 6, CAR_BODY, CAR_BODY_SHADE);
    car_poly(deck_highlight_x, deck_highlight_y, 4, CAR_BODY_LIGHT, CAR_BODY_LIGHT);
    car_line(151, 176, 245, 176, CAR_BODY_GLEAM);
    car_line(140, 193, 256, 193, CAR_BODY_GLEAM);

    car_poly(fascia_x, fascia_y, 8, CAR_FASCIA, CAR_DARK);
    car_rect(139, 196, 171, 203, CAR_BODY_SHADE);
    car_rect(142, 197, 158, 202, CAR_TAIL_LAMP);
    car_rect(160, 198, 168, 201, CAR_LAMP);
    car_rect(225, 198, 233, 201, CAR_LAMP);
    car_rect(235, 197, 258, 202, CAR_TAIL_LAMP);
    car_line(143, 197, 156, 197, CAR_BODY_GLEAM);
    car_line(240, 197, 254, 197, CAR_BODY_GLEAM);

    car_line(187, 198, 193, 198, CAR_METAL);
    car_poly(badge_x, badge_y, 8, CAR_METAL, C_WHITE);
    car_line(202, 198, 208, 198, CAR_METAL);

    car_poly(bumper_x, bumper_y, 7, CAR_DARK, CAR_DARK);
    car_line(136, 214, 260, 214, CAR_METAL);
    car_rect(148, 216, 160, 219, CAR_TIRE_SIDE);
    car_rect(236, 216, 248, 219, CAR_TIRE_SIDE);
    car_rect(151, 217, 158, 218, CAR_DARK);
    car_rect(239, 217, 246, 218, CAR_DARK);

    car_rect(178, 202, 218, 215, CAR_DARK);
    car_rect(181, 204, 215, 213, CAR_PLATE);
    car_rect(188, 206, 190, 210, CAR_PLATE_INK);
    car_rect(193, 206, 195, 210, CAR_PLATE_INK);
    car_rect(198, 206, 200, 210, CAR_PLATE_INK);
    car_rect(203, 206, 205, 210, CAR_PLATE_INK);
}

static void format_time(char *out, int size, uint32_t ms)
{
    snprintf(out, size, "%d:%02d.%02d", (int)(ms / 60000),
        (int)(ms / 1000 % 60), (int)(ms / 10 % 100));
}

static void draw_times(laptimer_t const *t)
{
    int const ink = C_WHITE;            /* readable on the dusk sky */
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
    text(6, 4, C_WHITE, &font_s, "LAP %d  CP %d/4", laps + 1, progress);
    if(fps)
        text_center(CX, 4, C_WHITE, &font_s, "FPS %d", fps);
    else
        text_center(CX, 4, C_WHITE, &font_s, "FPS --");
    text_right(DWIDTH - 6, 4, C_WHITE, &font_s, speed < 0 ? "R%02d  %s" : "%3d  %s",
        abs(speed) / FIX_ONE, names[surface]);
}

bool renderer_init(void)
{
    nodes = track_nodes();
    gate_node = track_gate_nodes();
    trees = track_trees();
    return init_sprites();
}

static void draw_world(game_state_t const *game, bool menu_background)
{
    tree_count = track_tree_count();
    int32_t fov_fp = game->camera.fov_fp;
    if(fov_fp < MIN_FOV * FIX_ONE)
        fov_fp = MIN_FOV * FIX_ONE;
    if(fov_fp > MAX_FOV * FIX_ONE)
        fov_fp = MAX_FOV * FIX_ONE;
    camera_focal_px = focal_for_fov(fov_fp);
    /* the tilt never changes: the horizon stays where it is at cruise FOV */
    int cruise_px = focal_for_fov(CRUISE_FOV * FIX_ONE)
        * CAMERA_PITCH_SIN_Q8 / CAMERA_PITCH_COS_Q8;
    camera_horizon_y = DHEIGHT / 2 - cruise_px;
    horizon_lock = camera_focal_px * CAMERA_PITCH_SIN_Q8 / CAMERA_PITCH_COS_Q8
        - cruise_px;
    view_bank = menu_background ? 0 : game->camera.bank_fp;
    car_skew = game->camera.skew * 3 / 4;
    camera_vertical_fp = game->camera_effects.vertical_fp;
    if(camera_vertical_fp > FIX_ONE)
        camera_vertical_fp = FIX_ONE;
    if(camera_vertical_fp < -FIX_ONE)
        camera_vertical_fp = -FIX_ONE;
    int vertical_shift = camera_vertical_fp / FIX_ONE;
    camera_t const *cam = &game->camera;
    int32_t car_depth = to_camera(game->car_x, game->car_y, cam).f;
    car_scale_fp = CAR_SCALE_FP;
    car_body_scale_fp = car_scale_fp * 8 / 5;
    draw_background(game->cam_heading, vertical_shift,
        menu_background);
    if(!menu_background)
        draw_island(cam);
    draw_road(cam);
    draw_trees(cam, car_depth, &game->vehicle_effects, vertical_shift);
}

void renderer_draw_menu_background(game_state_t const *game)
{
    draw_world(game, true);
}

void renderer_draw(game_state_t const *game)
{
    draw_world(game, false);
    draw_hud(game->speed, game->laps, game->next_gate, game->surface, game->fps);
    draw_times(&game->timer);
}
