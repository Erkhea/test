#include "physics.h"
#include "track.h"

#include <stdlib.h>

#define SUB TRACK_SUBDIVISIONS

/* ---- driving: world units (about 4 per metre) and seconds ---- */
#define WHEELBASE       10
#define STEER_TAN_Q8   105  /* tan of full front wheel angle (about 22 degrees) */
#define STEER_IN_MS    110  /* time for the front wheels to turn */
#define STEER_OUT_MS    70
#define MAX_YAW        115  /* degrees per second */
#define GRIP_ASPHALT   200  /* total tyre acceleration available */
#define GRIP_KERB      165
#define GRIP_GRASS      90
#define ENGINE_LOW      60  /* engine pull at a standstill */
#define ENGINE_HIGH     40  /* engine pull at top speed */
#define AERO_DRAG       30  /* at top speed, grows with speed squared */
#define ROLL_DRAG        5
#define GRASS_DRAG      50  /* extra at top speed */
#define BRAKE_DECEL    130
#define REVERSE_PULL    28
#define REVERSE_WAIT_MS 250 /* pause at a stop before reverse engages */

/* ---- camera: distance and FOV depend only on speed ---- */
#define TRAIL_FAST      66  /* distance at top speed (CAMERA_TRAIL when stopped) */
#define TRAIL_REVERSE   46  /* distance at full reverse speed */
#define FOV_PER_SPEED    5  /* speed units per degree: 0 = 75, 100 = 95, R30 = 69 */
#define FOLLOW_MS      170  /* heading lag: higher shows more of each turn */
#define EASE_MS        600  /* lower reacts faster, but can look like rolling back */
#define BANK_MAX      2000  /* Q16 slope, about 1.7 degrees; 0 turns it off */

static node_t const *nodes;
static int const *gate_node;
static tree_t const *trees;
static int tree_count;
static int nearest_index;
static int32_t steer_fp;    /* front wheel position, -FIX_ONE..FIX_ONE */
static int stopped_ms;

static int32_t node_distance2(int i, int32_t x, int32_t y)
{
    int32_t dx = x - nodes[i].x_fp / FIX_ONE, dy = y - nodes[i].y_fp / FIX_ONE;
    return dx * dx + dy * dy;
}

static surface_t find_surface(int32_t x_fp, int32_t y_fp)
{
    int32_t x = x_fp / FIX_ONE, y = y_fp / FIX_ONE;
    int best = nearest_index;
    int32_t best_d = node_distance2(best, x, y);
    for(int k = -SUB * 2; k <= SUB * 2; k++) {
        int i = (nearest_index + k + TRACK_NODE_COUNT) % TRACK_NODE_COUNT;
        int32_t d = node_distance2(i, x, y);
        if(d < best_d) {
            best = i;
            best_d = d;
        }
    }
    if(best_d > ROAD_HALF_WIDTH * ROAD_HALF_WIDTH)
        for(int i = 0; i < TRACK_NODE_COUNT; i++) {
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
        if(trees[i].style >= TREE_STYLE_COUNT)
            continue;       /* bushes, flowers and grass don't stop the car */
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

static int32_t smooth_toward(int32_t value, int32_t target, int32_t ms, int32_t time)
{
    return value + (target - value) * ms / time;
}

static void update_vehicle_effects(vehicle_effects_t *effects,
    int32_t old_heading, int32_t heading, int32_t old_speed, int32_t speed,
    int32_t acceleration, surface_t old_surface, surface_t surface,
    bool tree_impact, int32_t ms)
{
    int32_t speed_pct = abs(speed) * 100 / MAX_SPEED;
    if(speed_pct > 100)
        speed_pct = 100;

    int32_t turn = track_wrap_heading(heading - old_heading + 180 * FIX_ONE)
        - 180 * FIX_ONE;
    int32_t target_lean = 0;
    if(ms > 0) {
        int32_t turn_rate = turn * 1000 / ms;
        int32_t turn_pct = abs(turn_rate) * 100 / (120 * FIX_ONE);
        if(turn_pct > 100)
            turn_pct = 100;
        int32_t lateral_pct = speed_pct * turn_pct / 100;
        target_lean = turn > 0 ? -2 * FIX_ONE * lateral_pct / 100
            : 2 * FIX_ONE * lateral_pct / 100;
    }
    effects->lean_fp = smooth_toward(effects->lean_fp, target_lean,
        ms < 120 ? ms : 120, 120);

    int32_t target_pitch = acceleration >= 0
        ? acceleration * 3 / 2 / 42 : acceleration * 2 / 105;
    if(target_pitch > 3 * FIX_ONE / 2)
        target_pitch = 3 * FIX_ONE / 2;
    if(target_pitch < -2 * FIX_ONE)
        target_pitch = -2 * FIX_ONE;
    /* no squat at the moment of launch: it reads as rolling backwards */
    if(target_pitch > 0) {
        int32_t v = abs(speed) / FIX_ONE;
        target_pitch = target_pitch * (v < 30 ? v : 30) / 30;
    }
    effects->pitch_fp = smooth_toward(effects->pitch_fp, target_pitch, ms, 140);

    int32_t speed_units = abs(old_speed) / FIX_ONE;
    if(tree_impact)
        effects->suspension_velocity_fp -= (14 + speed_units / 10) * FIX_ONE;
    if(surface != old_surface) {
        int bump = surface == SURFACE_KERB ? 8
            : surface == SURFACE_GRASS ? 5 : 4;
        bump += speed_units / 20;
        effects->suspension_velocity_fp +=
            (surface == SURFACE_ASPHALT ? -bump : bump) * FIX_ONE;
    }
    if(effects->suspension_velocity_fp > 32 * FIX_ONE)
        effects->suspension_velocity_fp = 32 * FIX_ONE;
    if(effects->suspension_velocity_fp < -32 * FIX_ONE)
        effects->suspension_velocity_fp = -32 * FIX_ONE;
    if(ms > 0) {
        int32_t spring = -36 * effects->suspension_fp
            - 12 * effects->suspension_velocity_fp;
        effects->suspension_velocity_fp += spring * ms / 1000;
        effects->suspension_fp += effects->suspension_velocity_fp * ms / 1000;
        if(effects->suspension_fp > 4 * FIX_ONE)
            effects->suspension_fp = 4 * FIX_ONE;
        if(effects->suspension_fp < -4 * FIX_ONE)
            effects->suspension_fp = -4 * FIX_ONE;
    }
}

static int32_t clamp(int32_t v, int32_t low, int32_t high)
{
    return v < low ? low : v > high ? high : v;
}

static int32_t signed_angle(int32_t a)
{
    return track_wrap_heading(a + 180 * FIX_ONE) - 180 * FIX_ONE;
}

/* moves the camera part of the way to where the speed says it should be */
static void update_camera(game_state_t *game, camera_t *cam, int32_t speed,
    int32_t yaw_fp, int32_t ms)
{
    int32_t trail = CAMERA_TRAIL * FIX_ONE, fov = CRUISE_FOV * FIX_ONE;
    int32_t bank = 0;

    if(speed >= 0)
        trail += (TRAIL_FAST - CAMERA_TRAIL) * FIX_ONE
            * (speed / FIX_ONE) / (MAX_SPEED / FIX_ONE);
    else
        trail -= (CAMERA_TRAIL - TRAIL_REVERSE) * FIX_ONE
            * (-speed / FIX_ONE) / (MAX_REVERSE_SPEED / FIX_ONE);
    fov += speed / FOV_PER_SPEED;       /* negative when reversing */
    int32_t pct = clamp(abs(speed) * 100 / MAX_SPEED, 0, 100);
    bank = clamp(-yaw_fp / FIX_ONE * pct / 100 * BANK_MAX / 90,
        -BANK_MAX, BANK_MAX);

    int32_t step = ms < EASE_MS ? ms : EASE_MS;
    game->camera_distance_fp = smooth_toward(game->camera_distance_fp,
        trail, step, EASE_MS);
    cam->fov_fp = smooth_toward(cam->fov_fp, fov, step, EASE_MS);
    cam->bank_fp = smooth_toward(cam->bank_fp, bank, ms < 200 ? ms : 200, 200);
    if(!bank && abs(cam->bank_fp) < 40)
        cam->bank_fp = 0;

    /* rotation lags the car a little, which gives turns their weight */
    game->cam_heading = track_wrap_heading(game->cam_heading
        + signed_angle(game->heading - game->cam_heading) * ms / FOLLOW_MS);
    cam->sin = track_sin_q8(game->cam_heading);
    cam->cos = track_cos_q8(game->cam_heading);
    cam->skew = track_sin_q8(signed_angle(game->heading - game->cam_heading));
    cam->x = game->car_x - cam->sin * game->camera_distance_fp / FIX_ONE;
    cam->y = game->car_y - cam->cos * game->camera_distance_fp / FIX_ONE;
}

void physics_init(game_state_t *game, uint32_t best_time)
{
    nodes = track_nodes();
    gate_node = track_gate_nodes();
    trees = track_trees();
    tree_count = track_tree_count();
    nearest_index = gate_node[0];
    steer_fp = 0;
    stopped_ms = 0;
    *game = (game_state_t){ 0 };
    game->car_x = nodes[nearest_index].x_fp;
    game->car_y = nodes[nearest_index].y_fp;
    game->heading = nodes[nearest_index].heading_fp;
    game->cam_heading = game->heading;
    game->camera_distance_fp = CAMERA_TRAIL * FIX_ONE;
    camera_t *cam = &game->camera;
    cam->sin = track_sin_q8(game->cam_heading);
    cam->cos = track_cos_q8(game->cam_heading);
    cam->fov_fp = CRUISE_FOV * FIX_ONE;
    cam->x = game->car_x - cam->sin * game->camera_distance_fp / FIX_ONE;
    cam->y = game->car_y - cam->cos * game->camera_distance_fp / FIX_ONE;
    game->next_gate = 1;
    game->surface = SURFACE_ASPHALT;
    game->timer.best = best_time;
}

void physics_update(game_state_t *game, game_input_t const *input, int32_t ms)
{
    if(ms <= 0)
        return;
    int32_t car_x = game->car_x, car_y = game->car_y;
    int32_t heading = game->heading;
    int32_t speed = game->speed;                /* along the car */
    int32_t lateral_speed = game->lateral_speed; /* sideways */
    int next_gate = game->next_gate, laps = game->laps;
    surface_t surface = game->surface;
    laptimer_t timer = game->timer;
    int32_t old_heading = heading, old_speed = speed;
    surface_t old_surface = surface;

    int32_t grip = surface == SURFACE_ASPHALT ? GRIP_ASPHALT
        : surface == SURFACE_KERB ? GRIP_KERB : GRIP_GRASS;
    int32_t pct = clamp(abs(speed) * 100 / MAX_SPEED, 0, 100);

    /* longitudinal: engine - brake - air drag - rolling resistance */
    int32_t resist = ROLL_DRAG * FIX_ONE + AERO_DRAG * FIX_ONE * pct * pct / 10000;
    if(surface == SURFACE_GRASS)
        resist += GRASS_DRAG * FIX_ONE * pct / 100;
    int32_t engine = (ENGINE_LOW * 100 - (ENGINE_LOW - ENGINE_HIGH) * pct)
        * FIX_ONE / 100;
    int32_t brake = (BRAKE_DECEL < grip ? BRAKE_DECEL : grip) * FIX_ONE;

    if(speed == 0 && (input->brake || input->accelerate))
        stopped_ms += ms;
    else if(speed != 0)
        stopped_ms = 0;

    if(input->brake) {
        if(speed > 0)
            speed = approach_zero(speed, (brake + resist) * ms / 1000);
        else if(speed < 0 || stopped_ms >= REVERSE_WAIT_MS)
            speed -= REVERSE_PULL * FIX_ONE * ms / 1000;
    }
    else if(input->accelerate) {
        if(speed < 0)
            speed = approach_zero(speed, (brake + resist) * ms / 1000);
        else
            speed += (engine - resist) * ms / 1000;
    }
    else
        speed = approach_zero(speed, (resist + 6 * FIX_ONE) * ms / 1000);
    speed = clamp(speed, surface == SURFACE_GRASS ? -MAX_GRASS_REVERSE_SPEED
        : -MAX_REVERSE_SPEED, MAX_SPEED);

    /* how hard the tyres are already working forwards or backwards */
    int32_t along = (abs(speed) - abs(old_speed)) / FIX_ONE * 1000 / ms;
    along = clamp(along, -grip * 9 / 10, grip * 9 / 10);

    /*
     * Steering: the front wheels take a moment to turn, then the bicycle model
     * gives yaw rate = speed * tan(angle) / wheelbase. At speed the driver can
     * only use as much lock as the tyres can hold.
     */
    int32_t target = input->steer * FIX_ONE;
    int32_t response = input->steer ? STEER_IN_MS : STEER_OUT_MS;
    steer_fp = smooth_toward(steer_fp, target,
        ms < response ? ms : response, response);
    int32_t v = abs(speed) / FIX_ONE;
    int32_t yaw_limit = MAX_YAW;                /* degrees per second */
    int32_t geometric = v * STEER_TAN_Q8 * 57 / (WHEELBASE * 256);
    if(geometric < yaw_limit)
        yaw_limit = geometric;
    if(v) {
        int32_t held = grip * 9 / 10 * 57 / v;
        /* weight moves forward under braking and back under power */
        held = held * (100 - clamp(along / 10, -10, 10)) / 100;
        if(held < yaw_limit)
            yaw_limit = held;
    }
    int32_t yaw_fp = steer_fp * yaw_limit;
    if(speed < 0)
        yaw_fp = -yaw_fp;
    int32_t turned = yaw_fp * ms / 1000;
    heading = track_wrap_heading(heading + turned);

    /*
     * Lateral: turning the car leaves some of its motion sideways. The tyres
     * cancel it, up to whatever grip braking or power has not used, so the car
     * only slides when that runs out.
     */
    lateral_speed -= speed / 4 * turned / (FIX_ONE * 57 / 4);
    int32_t side_grip = track_isqrt(grip * grip - along * along);
    int32_t held = side_grip * FIX_ONE * ms / 1000;
    if(abs(lateral_speed) > held)   /* sliding also scrubs off speed */
        speed = approach_zero(speed, abs(lateral_speed) / 4 * ms / 1000);
    lateral_speed = approach_zero(lateral_speed, held);

    /* the clock starts when the car first moves */
    if(speed)
        timer.running = true;
    if(timer.running)
        timer.lap += ms;
    timer.flash -= ms;

    int sin_car = track_sin_q8(heading), cos_car = track_cos_q8(heading);
    int32_t forward_travel = speed * ms / 1000;
    int32_t lateral_travel = lateral_speed * ms / 1000;
    int32_t px = car_x, py = car_y;
    car_x += (sin_car * forward_travel + cos_car * lateral_travel) / FIX_ONE;
    car_y += (cos_car * forward_travel - sin_car * lateral_travel) / FIX_ONE;

    /* trees: block moves that go further in; backing away is allowed */
    int32_t depth = tree_penetration(car_x, car_y, sin_car, cos_car);
    bool tree_impact = false;
    bool at_sea = !track_on_land(car_x, car_y);
    if(at_sea || (depth > 0 && depth >= tree_penetration(px, py, sin_car, cos_car))) {
        car_x = px;
        car_y = py;
        tree_impact = speed != 0 || lateral_speed != 0;
        speed = 0;
        lateral_speed = 0;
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

    game->car_x = car_x;
    game->car_y = car_y;
    game->heading = heading;
    game->speed = speed;
    game->lateral_speed = lateral_speed;
    game->next_gate = next_gate;
    game->laps = laps;
    game->surface = surface;
    game->timer = timer;

    update_camera(game, &game->camera, speed, yaw_fp, ms);

    int32_t acceleration = (abs(speed) - abs(old_speed)) * 1000 / ms;
    update_vehicle_effects(&game->vehicle_effects, old_heading, heading,
        old_speed, speed, acceleration, old_surface, surface, tree_impact, ms);
    game->camera_effects.vertical_fp = smooth_toward(
        game->camera_effects.vertical_fp,
        clamp(game->vehicle_effects.suspension_fp / 8, -FIX_ONE, FIX_ONE),
        ms < 150 ? ms : 150, 150);
}
