// libglover64: Glover (N64, USA) as a drop-in library, in the style of libsm64.
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef _WIN32
#  ifdef LIBGLOVER64_BUILD
#    define GLOVER64_API __declspec(dllexport)
#  else
#    define GLOVER64_API __declspec(dllimport)
#  endif
#else
#  define GLOVER64_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*Glover64DebugPrintFunc)(const char* msg);

// Host collision, in the host's coordinates (Glover units, y up). Same shape as librayman64's callbacks.
// The library turns the answers into small collision planes around whatever the game is testing, so Glover's
// own physics (rolling, bouncing, sliding) runs against the host level.
typedef struct {
    // Height of the highest floor at or below (x, y, z), its normal and a surface type (0 normal), or -10000.
    float (*find_floor)(void* user, float x, float y, float z, float normal[3], int* surface);
    // Height of the lowest ceiling above (x, y, z), or 20000.
    float (*find_ceiling)(void* user, float x, float y, float z);
    // Push a sphere out of walls (pos is moved). Returns 1 and the wall normal if it moved.
    int (*resolve_walls)(void* user, float pos[3], float radius, float normal[3]);
    // Water surface height at (x, z), or -10000.
    float (*find_water)(void* user, float x, float z);
} Glover64Collision;

// Glover's (and his ball's) triangles for this frame, like libsm64's geometry buffers.
#define GLOVER64_TEXTURE_WIDTH 1024
#define GLOVER64_TEXTURE_HEIGHT 1024
#define GLOVER64_MAX_TRIANGLES 4096
typedef struct {
    float* position;   // num_triangles*3 xyz, relative to Glover's position (world orientation, y up)
    float* normal;     // xyz
    float* color;      // rgb 0..1
    float* uv;         // atlas uv 0..1 (glover64_texture_atlas)
    float* alpha;      // optional: per vertex 0..1
    uint8_t* part;     // optional: per triangle 1 = Glover, 2 = ball
    uint16_t num_triangles;
    int16_t* tex_index; // optional: per triangle texture index (glover64_texture_info) or -1 = untextured
} Glover64GeometryBuffers;

// Where one texture sits in the atlas. wrap_s/wrap_t: N64 clamp/mirror bits (1 mirror, 2 clamp, 0 wrap).
typedef struct {
    uint16_t atlas_x, atlas_y, width, height;
    uint8_t wrap_s, wrap_t;
    uint32_t hash;
} Glover64TextureInfo;

// Controller input for one tick. The stick is -1..1 relative to the host camera, whose horizontal look
// direction is (cam_look_x, cam_look_z); stick up means "away from the camera".
typedef struct {
    float stick_x, stick_y;
    float cam_look_x, cam_look_z;
    uint8_t button_a, button_b, button_z, button_start, button_l, button_r;
    uint8_t c_up, c_down, c_left, c_right;
} Glover64Inputs;

typedef struct {
    float position[3];        // host coordinates (Glover's centre)
    float velocity[3];        // game units per game frame
    float face_angle;         // radians about y
    float ball_position[3];   // host coordinates
    float ball_velocity[3];
    int16_t health, lives;
    int32_t action;           // the game's player state number
    uint8_t ball_form;        // 0 rubber, 1 bowling, 2 power, 3 bearing, 4 beach, 5 snow, 6 crystal
    uint32_t flags;
    uint32_t game_frame;
} Glover64State;

GLOVER64_API void glover64_register_debug_print_function(Glover64DebugPrintFunc f);
// Starts (or teleports) Glover at host position (x, y, z). The first call boots the game into its hub, which
// takes about half a second. Only one Glover exists; returns 0 (his id) or -1.
GLOVER64_API int glover64_create(float x, float y, float z);
GLOVER64_API void glover64_delete(int id);
GLOVER64_API void glover64_set_position(int id, float x, float y, float z);
// Retraces run per glover64_tick (default 3). The game updates once every three retraces, so 3 gives one game
// update per tick at 20 Hz.
GLOVER64_API void glover64_set_retraces_per_tick(int n);
GLOVER64_API void glover64_tick(int id, const Glover64Inputs* in, Glover64State* out, Glover64GeometryBuffers* geo);
// Starts one of the game's power-ups (the potion effects and ball forms); -1 clears them.
GLOVER64_API void glover64_powerup(int id, int powerup, int duration);
// Hurts Glover by amount (1 is one hit), with the game's hurt animation, sound and invulnerability time.
// Hits during that time are ignored. The damage happens on the next tick.
GLOVER64_API void glover64_hurt(int id, int amount);
// Sets Glover's hit points (0 to 3).
GLOVER64_API void glover64_set_health(int id, int health);
// Changes the ball's form: 0 rubber, 1 bowling, 2 power, 3 bearing, 4 beach, 5 snow, 6 crystal.
GLOVER64_API void glover64_set_ball_form(int id, int form);

// Sound: 16-bit stereo at glover64_audio_sample_rate(), produced by the game's own sound engine as it ticks.
// Only Glover's and his ball's sounds are kept (the hub he lives in is silent). Read whatever is available
// after each tick; unread sound is kept for about 3 seconds, then the oldest is dropped.
GLOVER64_API uint32_t glover64_audio_sample_rate(void);
GLOVER64_API uint32_t glover64_audio_available(void);                       // stereo frames
GLOVER64_API uint32_t glover64_audio_read(int16_t* out, uint32_t max_frames); // returns frames written
GLOVER64_API void glover64_set_volume(float volume);        // output gain, 1 = as the game mixes it
GLOVER64_API void glover64_set_music_volume(float volume);  // 0..1, default 0 (the game's music)
GLOVER64_API void glover64_set_sfx_volume(float volume);    // 0..1, default 1
// RGBA8 GLOVER64_TEXTURE_WIDTH x HEIGHT atlas; generation changes when textures are added.
GLOVER64_API const uint8_t* glover64_texture_atlas(int* generation);
GLOVER64_API int glover64_texture_count(void);
GLOVER64_API int glover64_texture_info(int index, Glover64TextureInfo* info);
// Replace the game's level collision with the host's (NULL restores the game's own).
GLOVER64_API void glover64_set_collision(const Glover64Collision* collision, void* user);
// rom: the user's Glover (USA) ROM, any byte order. Returns 1 on success.
GLOVER64_API int glover64_global_init(const uint8_t* rom, size_t rom_size);
GLOVER64_API void glover64_global_terminate(void);

#ifdef __cplusplus
}
#endif
