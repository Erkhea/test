#ifndef CGRACE_GAME_H
#define CGRACE_GAME_H

#include <stdbool.h>
#include <stdint.h>

#define FIX_ONE 256
#define ROAD_HALF_WIDTH 22
#define KERB_WIDTH 5
#define TREE_OFFSET (ROAD_HALF_WIDTH + 30)
#define TREE_RADIUS 3
#define TREE_SPACING_MIN 70
#define TREE_SPACING_VARIATION 30
#define TREE_RENDER_DISTANCE 700
#define CAR_HALF_WIDTH 11
#define CAR_HALF_LENGTH 8
#define MAX_REVERSE_SPEED (30 * FIX_ONE)
#define MAX_GRASS_REVERSE_SPEED (18 * FIX_ONE)
#define TRACK_SUBDIVISIONS 12
#define TRACK_WAYPOINT_COUNT 95
#define TRACK_NODE_COUNT (TRACK_WAYPOINT_COUNT * TRACK_SUBDIVISIONS)
#define TREE_STYLE_COUNT 3     /* styles below this are solid trees */
#define STYLE_BUSH 3
#define STYLE_FLOWERS 4
#define STYLE_TUFT 5
#define SPRITE_STYLES 6
#define MAX_SCENERY 900
#define GATE_COUNT 5
#define SAVE_NAME "RACER_L1.SAV"
#define FLASH_MS 3000
#define NEAR_FP (24 * FIX_ONE)
#define MIN_FOV 69
#define CRUISE_FOV 75
#define MAX_FOV 95
#define CAMERA_FRAME_Y 14
#define CAMERA_HEIGHT_FP (28 * FIX_ONE)     
#define CAMERA_PITCH_SIN_Q8 27
#define CAMERA_PITCH_COS_Q8 255
#define CAMERA_TRAIL 54
#define MAX_SPEED (100 * FIX_ONE)
#define FULL_TURN_FP (360 * FIX_ONE)
#define ANGLE_STEP_FP (5 * FIX_ONE)
#define MAX_FRAME_MS 100
#define FRAME_MS 16

typedef struct { int16_t x, y; int8_t gate; } track_waypoint_t;
typedef struct { int16_t x, y; } track_point_t;
typedef struct { int32_t x_fp, y_fp; uint8_t style, height, mirror; } tree_t;
typedef struct {
    int32_t x_fp, y_fp, distance_fp, heading_fp;
    int16_t tx, ty;
} node_t;
typedef struct {
    int32_t x, y, sin, cos, fov_fp;
    int32_t bank_fp;    /* horizon slope, Q16 */
    int32_t skew;       /* how far the car points away from the view, Q8 */
} camera_t;
typedef struct {
    uint32_t lap, last, best;
    int flash;
    bool running, record;
} laptimer_t;
typedef enum { SURFACE_ASPHALT, SURFACE_KERB, SURFACE_GRASS } surface_t;
typedef struct {
    int32_t lean_fp, pitch_fp;
    int32_t suspension_fp, suspension_velocity_fp;
} vehicle_effects_t;
typedef struct { int32_t vertical_fp; } camera_effects_t;

typedef struct {
    int32_t car_x, car_y, heading, cam_heading, speed, lateral_speed;
    int32_t camera_distance_fp;
    int next_gate, laps, fps;
    surface_t surface;
    camera_t camera;
    vehicle_effects_t vehicle_effects;
    camera_effects_t camera_effects;
    laptimer_t timer;
} game_state_t;

typedef struct {
    bool accelerate, brake;
    int steer;
} game_input_t;

#endif
