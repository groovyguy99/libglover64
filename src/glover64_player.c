// Glover for a host game: create, tick with host input, read back his state and triangles.
//
// The whole game runs underneath. On create the library plays a fixed controller script from power-on through
// the title and file menus into the hub (level 0), then hands the controller to the host. The host's level
// replaces the game's collision (glover64_collision.c). The game's own coordinates and the host's differ by an
// offset; whenever Glover wanders more than RECENTER units from where he started in the hub, he, the ball and
// the game camera are moved back and the offset absorbs the move, so he never reaches the hub's world portals.
#include "glover64_internal.h"
#include "libglover64.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define OBJ_GLOVER 0x802902D8u
#define OBJ_BALL 0x8029F978u
#define CAMERA_POS 0x8028F914u
#define CAMERA_YAW 0x8028F95Cu
#define GAME_STATE 0x801E7530u   // s8 state, then s8 level
#define FRAME_COUNTER 0x80201004u   // counts game updates (D_80201004)
#define PLAYER_HEALTH 0x80290194u
#define PLAYER_LIVES 0x80290190u
#define CHEAT_FLAGS 0x80297BECu   // bit 8: lives are never lost
#define PLAYER_ACTION 0x802903ACu  // pointer to the action block
#define BALL_FORM 0x8029F487u
#define PLAYER_FLAGS 0x80290300u
#define RECENTER 150.0f
#define STICK_MAX 79.0f

void g64_collision_set_offset(const float off[3]);
void g64_collision_get_offset(float off[3]);
int g64_render_capture(Glover64GeometryBuffers* out);
void g64_collision_queue_powerup(int powerup, int duration);
void g64_collision_queue_hurt(int amount);
void g64_collision_suspend(int on);
void g64_audio_apply_volumes(void);
void g64_audio_clear(void);
void g64_audio_set_quiet(int on);
void g64_audio_set_filter(int on);

static int g_alive;
static float g_home[3];         // Glover's game position when the hub was entered
static int g_retraces_per_tick = 3;   // the game updates once every three retraces (20 Hz)

// Power-on to the hub: Start on the title screen and the file menu, A through the file select, the language
// and intro screens. Each entry: first frame, last frame, buttons.
static const struct { int f0, f1; uint16_t b; } BOOT_SCRIPT[] = {
    { 1000, 1005, 0x1000 }, { 1400, 1405, 0x1000 },
    { 1600, 1605, 0x8000 }, { 1720, 1725, 0x8000 }, { 1840, 1845, 0x8000 }, { 1960, 1965, 0x8000 }, { 2080, 2085, 0x8000 },
    { 2200, 2205, 0x8000 }, { 2320, 2325, 0x8000 }, { 2440, 2445, 0x8000 }, { 2560, 2565, 0x8000 }, { 2680, 2685, 0x8000 },
    { 2800, 2805, 0x8000 }, { 2920, 2925, 0x8000 }, { 3040, 3045, 0x8000 }, { 3160, 3165, 0x8000 }, { 3280, 3285, 0x8000 },
    { 3400, 3405, 0x8000 }, { 4100, 4105, 0x8000 }, { 4160, 4165, 0x8000 }, { 4220, 4225, 0x8000 }, { 4280, 4285, 0x8000 },
    { 4340, 4345, 0x8000 }, { 4400, 4405, 0x8000 }, { 4460, 4465, 0x8000 }, { 4520, 4525, 0x8000 }, { 4580, 4585, 0x8000 },
    { 4640, 4645, 0x8000 }, { 4700, 4705, 0x8000 }, { 4760, 4765, 0x8000 }, { 4820, 4825, 0x8000 }, { 4880, 4885, 0x8000 },
    { 4940, 4945, 0x8000 }, { 5000, 5005, 0x8000 },
};
#define BOOT_FRAMES 5200

static int in_hub(void) { return (int8_t)g64_r8(GAME_STATE) == 4 && g64_r8(GAME_STATE + 1) == 0; }

static int boot_to_hub(void) {
    for (int i = 0; i < BOOT_FRAMES + 3000; i++) {
        uint16_t b = 0;
        for (size_t k = 0; k < sizeof BOOT_SCRIPT / sizeof BOOT_SCRIPT[0]; k++)
            if (i >= BOOT_SCRIPT[k].f0 && i <= BOOT_SCRIPT[k].f1) b |= BOOT_SCRIPT[k].b;
        g_g64.pad.buttons = b; g_g64.pad.stick_x = 0; g_g64.pad.stick_y = 0;
        g64_os_retrace();
        if (i >= BOOT_FRAMES && in_hub()) {
            // let the entry fade and the landing finish
            for (int k = 0; k < 300; k++) g64_os_retrace();
            return 1;
        }
    }
    g64_log("glover64: could not reach the hub (state %d level %d)", (int8_t)g64_r8(GAME_STATE), g64_r8(GAME_STATE + 1));
    return 0;
}

static void shift_world(const float d[3]) {
    // Moves Glover, the ball and the camera by -d (game units) and grows the host offset by d.
    uint32_t pts[] = { OBJ_GLOVER + 0x34, OBJ_BALL + 0x34, CAMERA_POS };
    for (size_t k = 0; k < sizeof pts / sizeof pts[0]; k++)
        for (int j = 0; j < 3; j++) g64_wf(pts[k] + (uint32_t)j * 4, g64_rf(pts[k] + (uint32_t)j * 4) - d[j]);
    float off[3]; g64_collision_get_offset(off);
    for (int j = 0; j < 3; j++) off[j] += d[j];
    g64_collision_set_offset(off);
}

static void recenter(void) {
    float d[3];
    for (int j = 0; j < 3; j++) d[j] = g64_rf(OBJ_GLOVER + 0x34 + (uint32_t)j * 4) - g_home[j];
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < RECENTER * RECENTER) return;
    shift_world(d);
}

GLOVER64_API void glover64_set_retraces_per_tick(int n) { g_retraces_per_tick = n < 1 ? 1 : n; }

GLOVER64_API int glover64_create(float x, float y, float z) {
    if (!g_g64.initialized) return -1;
    if (!g_alive) {
        g64_collision_suspend(1); g64_audio_set_quiet(1);
        int ok = in_hub() || boot_to_hub();
        g64_collision_suspend(0); g64_audio_set_quiet(0);
        g64_audio_set_filter(1);
        g64_w32(0x801EF490u, 0);   // the intro cutscene's timed sound table is still installed after the boot
        g64_audio_clear();   // the title music and menu sounds
        if (!ok) return -1;
        for (int j = 0; j < 3; j++) g_home[j] = g64_rf(OBJ_GLOVER + 0x34 + (uint32_t)j * 4);
        g64_w32(CHEAT_FLAGS, g64_r32(CHEAT_FLAGS) | 8);   // the host decides about lives
        g_alive = 1;
    }
    glover64_set_position(0, x, y, z);
    return 0;
}

GLOVER64_API void glover64_delete(int id) { (void)id; g_alive = 0; }

GLOVER64_API void glover64_set_position(int id, float x, float y, float z) {
    (void)id;
    if (!g_alive) return;
    // Put Glover back at his hub start and choose the offset so that is (x, y, z) for the host. The ball goes
    // beside him.
    float gp[3]; for (int j = 0; j < 3; j++) gp[j] = g64_rf(OBJ_GLOVER + 0x34 + (uint32_t)j * 4);
    float d[3] = { gp[0] - g_home[0], gp[1] - g_home[1], gp[2] - g_home[2] };
    shift_world(d);
    float off[3] = { x - g_home[0], y - g_home[1], z - g_home[2] };
    g64_collision_set_offset(off);
    float bp[3] = { g_home[0] + 30.0f, g_home[1] + 10.0f, g_home[2] };
    if (getenv("G64_KEEPBALL")) return;
    for (int j = 0; j < 3; j++) { g64_wf(OBJ_BALL + 0x34 + (uint32_t)j * 4, bp[j]); g64_wf(OBJ_BALL + 0x58 + (uint32_t)j * 4, 0); g64_wf(OBJ_GLOVER + 0x58 + (uint32_t)j * 4, 0); }
}

static void set_pad(const Glover64Inputs* in) {
    uint16_t b = 0;
    if (in->button_a) b |= 0x8000; if (in->button_b) b |= 0x4000; if (in->button_z) b |= 0x2000; if (in->button_start) b |= 0x1000;
    if (in->button_l) b |= 0x0020; if (in->button_r) b |= 0x0010;
    if (in->c_up) b |= 0x0008; if (in->c_down) b |= 0x0004; if (in->c_left) b |= 0x0002; if (in->c_right) b |= 0x0001;
    // The host's stick is relative to the host camera. Turn it into a world direction, then express that in the
    // game camera's frame (forward = (sin yaw, cos yaw), right = (-forward.z, forward.x)).
    float fx = in->cam_look_x, fz = in->cam_look_z, l = sqrtf(fx * fx + fz * fz);
    float sx = in->stick_x, sy = in->stick_y;
    if (l > 1e-4f) {
        fx /= l; fz /= l;
        float rx = -fz, rz = fx;
        float dx = sy * fx + sx * rx, dz = sy * fz + sx * rz;
        float yaw = g64_rf(CAMERA_YAW), gfx = sinf(yaw), gfz = cosf(yaw);
        sy = dx * gfx + dz * gfz;
        sx = dx * -gfz + dz * gfx;
    }
    float m = sqrtf(sx * sx + sy * sy); if (m > 1) { sx /= m; sy /= m; }
    g_g64.pad.buttons = b;
    g_g64.pad.stick_x = (int8_t)lroundf(sx * STICK_MAX);
    g_g64.pad.stick_y = (int8_t)lroundf(sy * STICK_MAX);
}

static void read_state(Glover64State* st) {
    float off[3]; g64_collision_get_offset(off);
    memset(st, 0, sizeof *st);
    for (int j = 0; j < 3; j++) {
        st->position[j] = g64_rf(OBJ_GLOVER + 0x34 + (uint32_t)j * 4) + off[j];
        st->velocity[j] = g64_rf(OBJ_GLOVER + 0x58 + (uint32_t)j * 4);
        st->ball_position[j] = g64_rf(OBJ_BALL + 0x34 + (uint32_t)j * 4) + off[j];
        st->ball_velocity[j] = g64_rf(OBJ_BALL + 0x58 + (uint32_t)j * 4);
    }
    st->face_angle = g64_rf(OBJ_GLOVER + 0x7C);
    st->health = (int16_t)g64_r32(PLAYER_HEALTH);
    st->lives = (int16_t)g64_r32(PLAYER_LIVES);
    uint32_t act = g64_r32(PLAYER_ACTION);
    st->action = act ? (int16_t)g64_r16(act + 4) : -1;
    st->ball_form = g64_r8(BALL_FORM);
    st->flags = g64_r32(PLAYER_FLAGS);
    st->game_frame = g64_r32(FRAME_COUNTER);
}

GLOVER64_API void glover64_tick(int id, const Glover64Inputs* in, Glover64State* out, Glover64GeometryBuffers* geo) {
    (void)id;
    if (!g_alive) return;
    g64_audio_apply_volumes();
    for (int k = 0; k < g_retraces_per_tick; k++) {
        set_pad(in);   // the camera may have turned since the last retrace
        g64_os_retrace();
    }
    recenter();
    if (out) read_state(out);
    if (geo) geo->num_triangles = (uint16_t)g64_render_capture(geo);
}

GLOVER64_API void glover64_powerup(int id, int powerup, int duration) {
    (void)id;
    if (!g_alive) return;
    g64_collision_queue_powerup(powerup, duration);
}

// Ball forms are the game's power-ups 7..12 (form n is power-up n + 6, measured: 7 bowling, 8 power,
// 9 bearing, 10 beach, 12 crystal), started with no time limit. The snowball (5) has no power-up of its own
// (11 only grows it while rolling on snow), so it is set directly. Form 0 (the rubber ball) clears them.
GLOVER64_API void glover64_set_ball_form(int id, int form) {
    (void)id;
    if (!g_alive || form < 0 || form > 6) return;
    if (form == 0) { g64_collision_queue_powerup(-1, 0); return; }
    const int powerup = form == 5 ? -105 : form + 6;
    g64_log("ball form %d -> power-up %d", form, powerup);
    g64_collision_queue_powerup(powerup, -1);
}

GLOVER64_API void glover64_hurt(int id, int amount) {
    (void)id;
    if (!g_alive || amount <= 0) return;
    if (getenv("G64_HURTLOG")) g64_log("hurt queued %d", amount);
    g64_collision_queue_hurt(amount);
}

GLOVER64_API void glover64_set_health(int id, int health) {
    (void)id;
    if (!g_alive) return;
    g64_w32(PLAYER_HEALTH, (uint32_t)(health < 0 ? 0 : health > 3 ? 3 : health));
}
