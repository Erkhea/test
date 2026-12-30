#include "menu.h"

#include "cg.h"
#include "menu_art.h"
#include "renderer.h"
#include "track.h"

#define MENU_ITEM_COUNT 5

/* must match ROW_X, ROW_Y, ROW_W, ROW_H in tools/gen_menu.py */
#define ROW_X 20
#define ROW_Y 96
#define ROW_W 107
#define ROW_H 17

/* must match TROW_X etc. in tools/gen_menu.py */
#define TRACK_COUNT 5
#define TROW_X 20
#define TROW_Y 84
#define TROW_W 129
#define TROW_H 18

enum { ITEM_RACE, ITEM_CREATOR, ITEM_GARAGE, ITEM_SETTINGS, ITEM_EXIT };

static void set_state(menu_state_t *menu, app_state_t state)
{
    if(menu->state != state) {
        menu->state = state;
        menu->redraw_background = true;
    }
}

void menu_init(menu_state_t *menu, bool cpu_boost)
{
    *menu = (menu_state_t){
        .state = STATE_MAIN_MENU,
        .cpu_boost = cpu_boost,
        .redraw_background = true,
    };
}

static void activate(menu_state_t *menu)
{
    switch(menu->selection) {
    case ITEM_RACE:
        menu->track = 0;
        set_state(menu, STATE_TRACK_SELECT);
        break;
    case ITEM_SETTINGS:
        set_state(menu, STATE_SETTINGS);
        break;
    case ITEM_EXIT:
        set_state(menu, STATE_EXIT);
        break;
    default:    /* Unimplemented entries show the placeholder. */
        menu->coming_soon = true;
        break;
    }
}

/* first press of an item's number highlights it, a second press opens it */
static void number_keys(menu_state_t *menu)
{
    int const keys[MENU_ITEM_COUNT] = { K_1, K_2, K_3, K_4, K_5 };
    for(int i = 0; i < MENU_ITEM_COUNT; i++) {
        if(!key_pressed(keys[i]))
            continue;
        if(menu->selection == i)
            activate(menu);
        else {
            menu->selection = i;
            menu->coming_soon = false;
        }
        return;
    }
}

static void update_track_select(menu_state_t *menu)
{
    int const keys[TRACK_COUNT] = { K_1, K_2, K_3, K_4, K_5 };
    if(key_pressed(K_BACK)) {
        set_state(menu, STATE_MAIN_MENU);
        return;
    }
    if(key_pressed(K_UP))
        menu->track = (menu->track + TRACK_COUNT - 1) % TRACK_COUNT;
    if(key_pressed(K_DOWN))
        menu->track = (menu->track + 1) % TRACK_COUNT;
    bool open = key_pressed(K_EXE);
    for(int i = 0; i < TRACK_COUNT; i++) {
        if(key_pressed(keys[i])) {      /* highlight first, then open */
            open = menu->track == i;
            menu->track = i;
        }
    }
    if(open && menu->track == 0)        /* the other circuits are not built */
        set_state(menu, STATE_PLAYING);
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
        if(key_pressed(K_EXE))
            activate(menu);
        else
            number_keys(menu);
        break;

    case STATE_TRACK_SELECT:
        update_track_select(menu);
        break;

    case STATE_SETTINGS:
        if(key_pressed(K_BACK))
            set_state(menu, STATE_MAIN_MENU);
        else if(key_pressed(K_EXE) || key_pressed(K_LEFT) || key_pressed(K_RIGHT)) {
            menu->cpu_boost = !menu->cpu_boost;
            menu->redraw_background = true;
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

/* ---- spinning 3D car ---- */
#define CAR_CX 274
#define CAR_CY 116
#define VIEW_DISTANCE (320 * 16)
#define VIEW_SCALE 320          /* size of the car, 256 = 1 pixel per unit */
#define TILT_SIN 87             /* camera looks down about 20 degrees (Q8) */
#define TILT_COS 241
#define SPIN_MS 6283            /* dropped Minecraft item: 1 radian a second */
#define BOB_MS 3142             /* and one bob every half turn */
#define BOB_PX 5
#define HALF_W 27               /* half the body width */

typedef struct { int8_t x, y, z; } vec_t;       /* x right, y up, z forward */
typedef struct { int32_t x, y, z; } point3_t;   /* view space, 1/16 units */
typedef struct { uint8_t r, g, b; } paint_t;

static paint_t const RED = { 31, 4, 3 }, RED_DEEP = { 21, 1, 2 },
    RED_LIGHT = { 31, 14, 10 }, DARK = { 4, 5, 7 }, BLACK = { 1, 1, 2 },
    TYRE = { 3, 3, 4 }, RIM = { 24, 26, 27 }, RIM_DARK = { 11, 12, 14 },
    BRAKE = { 31, 22, 3 }, LAMP = { 24, 0, 1 }, LED = { 31, 11, 9 },
    AMBER = { 31, 20, 2 }, WHITE = { 30, 31, 31 }, PLATE = { 31, 31, 28 },
    LEATHER = { 24, 17, 10 }, LEATHER_DEEP = { 16, 10, 6 },
    CHROME = { 22, 24, 26 };

static int spin_sin, spin_cos, car_screen_y;

static int colour(paint_t c, int shade)
{
    return C_RGB(c.r * shade / 256, c.g * shade / 256, c.b * shade / 256);
}

/* turns a direction or point with the spin, then tips it toward the viewer */
static point3_t rotate(int x, int y, int z)
{
    int32_t rx = (x * spin_cos + z * spin_sin) / 16;    /* Q8 -> 1/16 */
    int32_t rz = (z * spin_cos - x * spin_sin) / 16;
    int32_t ry = y * 16;
    return (point3_t){ rx, (ry * TILT_COS + rz * TILT_SIN) / 256,
        (rz * TILT_COS - ry * TILT_SIN) / 256 };
}

static void to_screen(point3_t p, int *x, int *y)
{
    int32_t depth = VIEW_DISTANCE + p.z;
    int32_t scale = VIEW_SCALE * (VIEW_DISTANCE / 16) / 256;
    *x = CAR_CX + p.x * scale / depth;
    *y = car_screen_y - p.y * scale / depth;
}

static void point(int x, int y, int z, int *sx, int *sy)
{
    to_screen(rotate(x, y - 22, z), sx, sy);
}

/* a filled shape in one flat colour; used for details on a visible surface */
static void poly(vec_t const *v, int count, int color)
{
    int x[16], y[16];
    for(int i = 0; i < count; i++)
        point(v[i].x, v[i].y, v[i].z, &x[i], &y[i]);
    dpoly(x, y, count, color, color);
}

static void line(int x0, int y0, int z0, int x1, int y1, int z1,
    int color, bool thick)
{
    int ax, ay, bx, by;
    point(x0, y0, z0, &ax, &ay);
    point(x1, y1, z1, &bx, &by);
    dline(ax, ay, bx, by, color);
    if(thick) {
        dline(ax + 1, ay, bx + 1, by, color);
        dline(ax, ay + 1, bx, by + 1, color);
    }
}

/*
 * Draws a flat face if its outward side (nx, ny, nz) is toward the viewer,
 * lit from the upper left. Returns whether it was drawn.
 */
static bool face(vec_t const *v, int count, int nx, int ny, int nz, paint_t c)
{
    point3_t first = rotate(v[0].x, v[0].y - 22, v[0].z);
    point3_t n = rotate(nx, ny, nz);
    if((int64_t)n.x * first.x + (int64_t)n.y * first.y
        + (int64_t)n.z * (first.z + VIEW_DISTANCE) >= 0)
        return false;
    int length = track_isqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    int light = length ? (-n.x + 2 * n.y - 2 * n.z) * 256 / (3 * length) : 0;
    poly(v, count, colour(c, 160 + (light > 0 ? light * 96 / 256 : 0)));
    return true;
}

static void box(int x0, int x1, int y0, int y1, int z0, int z1, paint_t c)
{
    vec_t top[] = { {x0,y1,z0}, {x1,y1,z0}, {x1,y1,z1}, {x0,y1,z1} };
    vec_t back[] = { {x0,y0,z0}, {x1,y0,z0}, {x1,y1,z0}, {x0,y1,z0} };
    vec_t front[] = { {x0,y0,z1}, {x1,y0,z1}, {x1,y1,z1}, {x0,y1,z1} };
    vec_t left[] = { {x0,y0,z0}, {x0,y1,z0}, {x0,y1,z1}, {x0,y0,z1} };
    vec_t right[] = { {x1,y0,z0}, {x1,y1,z0}, {x1,y1,z1}, {x1,y0,z1} };
    face(back, 4, 0, 0, -64, c);
    face(front, 4, 0, 0, 64, c);
    face(left, 4, -64, 0, 0, c);
    face(right, 4, 64, 0, 0, c);
    face(top, 4, 0, 64, 0, c);
}

/* a 16-sided disc in the plane of the car's side */
static void disc(int x, int y, int z, int radius, paint_t c)
{
    vec_t v[16];
    for(int i = 0; i < 16; i++) {
        int32_t a = i * 45 * FIX_ONE / 2;
        v[i] = (vec_t){ x, y + (track_sin_q8(a) * radius + 128) / 256,
            z + (track_cos_q8(a) * radius + 128) / 256 };
    }
    poly(v, 16, colour(c, 256));
}

/* the part of a tyre that shows underneath, set inside the body */
static void tread(int side, int z)
{
    box(side < 0 ? -HALF_W : 17, side < 0 ? -17 : HALF_W, 2, 12,
        z - 9, z + 9, TYRE);
    box(side < 0 ? -HALF_W : 17, side < 0 ? -17 : HALF_W, 0, 2,
        z - 5, z + 5, TYRE);
}

/* a whole wheel, flush with the side panel */
static void wheel(int side, int z)
{
    int x = side * HALF_W;
    disc(x, 11, z, 13, BLACK);          /* arch */
    disc(x, 11, z, 11, TYRE);
    disc(x, 11, z, 8, RIM);
    disc(x, 11, z, 6, BLACK);
    int cx, cy;
    point(x, 11, z, &cx, &cy);
    box(x, x, 12, 16, z + 2, z + 5, BRAKE);     /* caliper */
    for(int i = 0; i < 5; i++) {                /* twin spokes */
        int32_t a = (i * 72 + 18) * FIX_ONE;
        for(int k = -9; k <= 9; k += 18) {
            int32_t b = track_wrap_heading(a + k * FIX_ONE);
            int px, py;
            point(x, 11 + (track_sin_q8(b) * 7 + 128) / 256,
                z + (track_cos_q8(b) * 7 + 128) / 256, &px, &py);
            dline(cx, cy, px, py, colour(RIM, 256));
        }
    }
    disc(x, 11, z, 2, RIM_DARK);
}

#define SIDE_POINTS 9

/* side outline: (z, y), a long low wedge from the tail to the nose */
static int8_t const outline[SIDE_POINTS][2] = {
    { -62, 10 }, { -64, 29 }, { -58, 32 }, { -38, 33 }, { 16, 30 },
    { 64, 16 }, { 64, 12 }, { 56, 8 }, { -56, 8 },
};

/* a seven-segment digit on the plate; bit 0 is the top, going round */
static void digit(int x, int segments)
{
    static int8_t const s[7][4] = {     /* x, y offsets within the digit */
        { 0, 8, 5, 8 }, { 5, 8, 5, 4 }, { 5, 4, 5, 0 }, { 0, 0, 5, 0 },
        { 0, 4, 0, 0 }, { 0, 8, 0, 4 }, { 0, 4, 5, 4 },
    };
    for(int i = 0; i < 7; i++)
        if(segments >> i & 1)
            line(x + s[i][0], 13 + s[i][1], -65, x + s[i][2], 13 + s[i][3], -65,
                colour(BLACK, 256), true);
}

static void tail(void)
{
    vec_t band[] = { {-25,19,-64}, {25,19,-64}, {25,28,-64}, {-25,28,-64} };
    poly(band, 4, colour(BLACK, 256));
    for(int s = -1; s <= 1; s += 2) {
        vec_t lamp[] = { {s*24,20,-64}, {s*11,20,-64}, {s*13,27,-64},
            {s*24,27,-64} };
        poly(lamp, 4, colour(LAMP, 256));
        line(s * 23, 26, -65, s * 14, 26, -65, colour(LED, 256), false);
        line(s * 23, 23, -65, s * 17, 23, -65, colour(LED, 256), true);
        line(s * 23, 21, -65, s * 17, 21, -65, colour(AMBER, 256), false);
        line(s * 13, 22, -65, s * 14, 25, -65, colour(WHITE, 256), true);
    }
    vec_t diffuser[] = { {-20,10,-63}, {20,10,-63}, {17,13,-63}, {-17,13,-63} };
    poly(diffuser, 4, colour(BLACK, 256));
    for(int s = -1; s <= 1; s += 2)     /* exhaust tips */
        box(s < 0 ? -22 : 17, s < 0 ? -17 : 22, 11, 14, -65, -63, CHROME);
    vec_t plate[] = { {-10,11,-64}, {10,11,-64}, {10,23,-64}, {-10,23,-64} };
    poly(plate, 4, colour(PLATE, 256));
    digit(-7, 0x7d);    /* 6 */
    digit(2, 0x07);     /* 7 */
}

/* floor of the open cockpit, drawn on the deck */
static void cockpit(void)
{
    vec_t rim[] = { {-23,33,-34}, {23,33,-34}, {23,30,16}, {-23,30,16} };
    vec_t well[] = { {-21,33,-31}, {21,33,-31}, {21,30,14}, {-21,30,14} };
    vec_t tunnel[] = { {-3,33,-22}, {3,33,-22}, {3,31,10}, {-3,31,10} };
    poly(rim, 4, colour(LEATHER_DEEP, 256));
    poly(well, 4, colour(DARK, 256));
    poly(tunnel, 4, colour(BLACK, 256));
    for(int s = -1; s <= 1; s += 2) {
        vec_t cushion[] = { {s*5,33,-18}, {s*18,33,-18}, {s*17,31,-2},
            {s*6,31,-2} };
        poly(cushion, 4, colour(LEATHER, 256));
        line(s * 9, 33, -17, s * 9, 31, -3, colour(LEATHER_DEEP, 256), false);
        line(s * 14, 33, -17, s * 14, 31, -3, colour(LEATHER_DEEP, 256), false);
    }
    line(0, 32, -6, 0, 36, -3, colour(CHROME, 256), true);     /* gear stick */
}

static void body(void)
{
    for(int i = 0; i < SIDE_POINTS; i++) {
        int8_t const *a = outline[i], *b = outline[(i + 1) % SIDE_POINTS];
        vec_t strip[] = { {-HALF_W,a[1],a[0]}, {HALF_W,a[1],a[0]},
            {HALF_W,b[1],b[0]}, {-HALF_W,b[1],b[0]} };
        int dz = b[0] - a[0], dy = b[1] - a[1];
        if(!face(strip, 4, 0, dz, -dy, i >= 5 ? DARK : i == 0 ? RED_DEEP : RED))
            continue;
        if(i == 0)
            tail();
        if(i == 3)
            cockpit();
        if(i == 2)                                      /* boot lid lip */
            line(-24, 33, -38, 24, 33, -38, colour(RED_DEEP, 256), false);
        if(i == 4) {                                    /* bonnet and lamps */
            for(int s = -1; s <= 1; s += 2) {
                vec_t lamp[] = { {s*25,22,44}, {s*19,22,45}, {s*13,18,57},
                    {s*23,18,56} };
                poly(lamp, 4, colour(BLACK, 256));
                line(s * 23, 21, 47, s * 20, 19, 54, colour(WHITE, 256), true);
                line(s * 19, 21, 47, s * 15, 19, 55, colour(WHITE, 256), false);
                line(s * 9, 29, 20, s * 11, 19, 54, colour(RED_DEEP, 256), false);
                line(s * 8, 29, 20, s * 10, 19, 54, colour(RED_LIGHT, 256), false);
            }
        }
    }
    for(int s = -1; s <= 1; s += 2) {
        vec_t flank[SIDE_POINTS];
        for(int i = 0; i < SIDE_POINTS; i++)
            flank[i] = (vec_t){ s * HALF_W, outline[i][1], outline[i][0] };
        if(!face(flank, SIDE_POINTS, s * 64, 0, 0, RED))
            continue;
        int x = s * HALF_W;
        vec_t skirt[] = { {x,8,-56}, {x,12,-60}, {x,12,60}, {x,8,56} };
        vec_t intake[] = { {x,25,-24}, {x,24,-14}, {x,16,-24} };
        face(skirt, 4, s * 64, 0, 0, DARK);
        poly(intake, 3, colour(BLACK, 256));
        line(x, 29, -60, x, 28, 14, colour(RED_LIGHT, 256), false);  /* shine */
        line(x, 28, 14, x, 17, 56, colour(RED_LIGHT, 256), false);
        line(x, 30, -12, x, 13, -10, colour(RED_DEEP, 256), false); /* door */
        line(x, 13, -10, x, 13, 18, colour(RED_DEEP, 256), false);
        line(x, 13, 18, x, 27, 20, colour(RED_DEEP, 256), false);
        line(x, 26, -5, x, 26, 0, colour(CHROME, 256), true);        /* handle */
        wheel(s, -40);
        wheel(s, 38);
    }
}

static void seat(int x)
{
    box(x - 7, x + 7, 31, 41, -23, -18, LEATHER);       /* backrest */
    box(x - 4, x + 4, 42, 46, -23, -19, LEATHER_DEEP);  /* headrest */
    line(x, 41, -21, x, 42, -21, colour(CHROME, 256), true);
}

static void roll_hoop(int x)
{
    int c = colour(CHROME, 256);
    line(x - 6, 32, -29, x - 4, 43, -29, c, true);
    line(x - 4, 43, -29, x + 4, 43, -29, c, true);
    line(x + 4, 43, -29, x + 6, 32, -29, c, true);
}

static void dashboard(void)
{
    box(-21, 21, 30, 34, 9, 14, BLACK);
    int c = colour(BLACK, 256), shine = colour(CHROME, 256);
    int x[8], y[8];
    for(int i = 0; i < 8; i++)      /* steering wheel */
        point(-11 + (track_cos_q8(i * 45 * FIX_ONE) * 6) / 256,
            36 + (track_sin_q8(i * 45 * FIX_ONE) * 5) / 256, 4, &x[i], &y[i]);
    for(int i = 0; i < 8; i++) {
        int j = (i + 1) % 8;
        dline(x[i], y[i], x[j], y[j], c);
        dline(x[i], y[i] + 1, x[j], y[j] + 1, c);
    }
    line(-11, 33, 9, -11, 36, 4, shine, false);
}

/* clear glass: only the slim frame shows */
static void windscreen(void)
{
    int post = colour(RED, 230), edge = colour(BLACK, 256);
    for(int s = -1; s <= 1; s += 2) {
        line(s * 23, 30, 17, s * 19, 45, 2, post, true);
        line(s * 21, 31, 16, s * 18, 44, 2, edge, false);
    }
    line(-19, 45, 2, 19, 45, 2, post, true);
    line(-18, 44, 3, 18, 44, 3, edge, false);
    line(-23, 30, 17, 23, 30, 17, edge, false);
    line(9, 42, 5, 15, 35, 11, colour(WHITE, 256), false);      /* glint */
}

static void mirror(int s)
{
    box(s < 0 ? -32 : HALF_W, s < 0 ? -HALF_W : 32, 29, 31, 9, 12, DARK);
    box(s * 33 - 4, s * 33 + 4, 30, 36, 8, 13, RED);
}

/* everything standing above the deck, drawn furthest first */
static void fittings(void)
{
    enum { HOOP_L, HOOP_R, SEAT_L, SEAT_R, DASH, SCREEN, MIRROR_L, MIRROR_R, N };
    static int8_t const centre[N][2] = {   /* x, z */
        { -11, -29 }, { 11, -29 }, { -11, -20 }, { 11, -20 },
        { 0, 7 }, { 0, 10 }, { -33, 10 }, { 33, 10 },
    };
    int order[N];
    int32_t depth[N];
    for(int i = 0; i < N; i++) {
        depth[i] = rotate(centre[i][0], 0, centre[i][1]).z;
        int j = i;
        for(; j && depth[order[j - 1]] < depth[i]; j--)
            order[j] = order[j - 1];
        order[j] = i;
    }
    for(int i = 0; i < N; i++) {
        switch(order[i]) {
        case HOOP_L: roll_hoop(-11); break;
        case HOOP_R: roll_hoop(11); break;
        case SEAT_L: seat(-11); break;
        case SEAT_R: seat(11); break;
        case DASH: dashboard(); break;
        case SCREEN: windscreen(); break;
        case MIRROR_L: mirror(-1); break;
        default: mirror(1); break;
        }
    }
}

static void draw_spinning_car(uint32_t now)
{
    int32_t turn = now % SPIN_MS * (360 * FIX_ONE) / SPIN_MS;
    int bob = track_sin_q8(now % BOB_MS * (360 * FIX_ONE) / BOB_MS);
    spin_sin = track_sin_q8(turn);
    spin_cos = track_cos_q8(turn);

    drect(150, 34, DWIDTH - 1, 202, art_palette[0]);    /* plain background */

    /* shadow stays on the ground while the car bobs */
    car_screen_y = CAR_CY + 16;
    int size = 256 - bob / 8;
    static int8_t const oval[8][2] = {
        { 34, 30 }, { 14, 66 }, { -14, 66 }, { -34, 30 },
        { -34, -30 }, { -14, -66 }, { 14, -66 }, { 34, -30 },
    };
    int x[8], y[8];
    for(int i = 0; i < 8; i++)
        to_screen(rotate(oval[i][0] * size / 256, -22, oval[i][1] * size / 256),
            &x[i], &y[i]);
    dpoly(x, y, 8, C_RGB(26, 26, 25), C_RGB(26, 26, 25));

    car_screen_y = CAR_CY - 10 - bob * BOB_PX / 256;
    for(int s = -1; s <= 1; s += 2) {
        tread(s, -40);
        tread(s, 38);
    }
    body();
    fittings();
}

/* the static art is redrawn only on changes; the car is redrawn every frame */
static void draw_main_menu(menu_state_t *menu)
{
    static uint8_t const *const rows[MENU_ITEM_COUNT] = {
        art_row0, art_row1, art_row2, art_row3, art_row4,
    };
    if(menu->redraw_background || menu->selection != menu->drawn_selection
        || menu->coming_soon != menu->drawn_coming_soon) {
        blit_art(art_base, 0, 0, DWIDTH, DHEIGHT);
        blit_art(rows[menu->selection], ROW_X,
            ROW_Y + menu->selection * ROW_H, ROW_W, ROW_H);
        if(menu->coming_soon)
            blit_art(art_soon, ROW_X, 184, 107, 13);
        menu->drawn_selection = menu->selection;
        menu->drawn_coming_soon = menu->coming_soon;
        menu->redraw_background = false;
    }
    draw_spinning_car(cg_ms());
}

static bool draw_track_select(menu_state_t *menu)
{
    static uint8_t const *const rows[TRACK_COUNT] = {
        art_trow0, art_trow1, art_trow2, art_trow3, art_trow4,
    };
    if(!menu->redraw_background && menu->track == menu->drawn_selection)
        return false;
    blit_art(art_tracks, 0, 0, DWIDTH, DHEIGHT);
    blit_art(rows[menu->track], TROW_X, TROW_Y + menu->track * TROW_H,
        TROW_W, TROW_H);
    if(menu->track)
        blit_art(art_nocard, 170, 38, 207, 149);
    menu->drawn_selection = menu->track;
    menu->redraw_background = false;
    return true;
}

static bool draw_settings(menu_state_t *menu)
{
    if(!menu->redraw_background)
        return false;
    ui_frame("Settings");
    text(24, 48, CG_DIM, &font_s, "PERFORMANCE");
    drect(18, 68, DWIDTH - 19, 113, C_RGB(29, 29, 27));
    text(30, 82, CG_FG, &font_m, "CPU Boost");
    text_right(DWIDTH - 30, 82,
        menu->cpu_boost ? C_RGB(3, 18, 5) : C_RGB(18, 5, 5), &font_m,
        menu->cpu_boost ? "ON" : "OFF");
    text(30, 126, CG_DIM, &font_s,
        menu->cpu_boost ? "Faster CPU clock" : "Normal CPU clock");
    ui_hint("EXE / LEFT / RIGHT: toggle     BACK: menu");
    menu->redraw_background = false;
    return true;
}

bool menu_draw(menu_state_t *menu, game_state_t const *game)
{
    if(menu->state == STATE_MAIN_MENU) {
        draw_main_menu(menu);
        return true;
    }
    if(menu->state == STATE_TRACK_SELECT)
        return draw_track_select(menu);
    if(menu->state == STATE_SETTINGS)
        return draw_settings(menu);
    if(menu->redraw_background) {
        renderer_draw_menu_background(game);
        menu->redraw_background = false;
    }
    return true;
}
