// Glover's sound. The game's audio thread builds a command list each audio frame and starts it as an RSP task;
// the audio microcode (recompiled, src/rsp) runs it on the CPU and writes 16-bit stereo samples into RDRAM.
// The game then hands that buffer to the audio interface, where it is copied into a ring the host reads from.
//
// Music and sound effects have separate volumes in the game's own options (0..160). The library sets those
// options every tick: music is off unless the host turns it on, because the host usually has its own music.
#include "glover64_internal.h"
#include "libglover64.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

int glover64_rsp_run_audio(uint8_t* rdram, const uint32_t* task);
void glover64_rsp_init(void);

#define SFX_VOLUME 0x801E65C0u     // s32 0..160
#define MUSIC_VOLUME 0x801E65C4u   // s32 0..160
#define MUSIC_MASTER 0x801E7658u  // s16, the ramped music master volume
#define RING (1 << 16)             // stereo frames

static int16_t g_ring[RING * 2];
static uint32_t g_head, g_tail;    // frames written / read
static uint32_t g_rate = 22050;
static int g_rsp_ready;
static float g_volume = 1.0f, g_music = 0.0f, g_sfx = 1.0f;
static uint32_t g_audio_tasks;
static int g_quiet;

void g64_audio_task(uint32_t task) {
    if (!g_rsp_ready) { glover64_rsp_init(); g_rsp_ready = 1; }
    g_audio_tasks++;
    uint32_t t[16];
    for (int i = 0; i < 16; i++) t[i] = g64_r32(task + (uint32_t)i * 4);
    t[4] |= 0x80000000u; t[6] |= 0x80000000u; t[12] &= 0x1FFFFFFFu;   // ucode, ucode data, data pointer
    glover64_rsp_run_audio(g_g64.rdram, t);
}

void g64_ai_frequency(uint32_t hz) {
    // osAiSetFrequency gets the wanted rate; the hardware rate is close enough to it.
    if (hz >= 8000 && hz <= 48000) g_rate = hz;
}

void g64_ai_buffer(uint32_t addr, uint32_t len) {
    addr |= 0x80000000u;
    uint32_t frames = len / 4;
    for (uint32_t i = 0; i < frames; i++) {
        if (g_head - g_tail >= RING) g_tail++;   // the host is not reading: drop the oldest
        uint32_t k = (g_head++ % RING) * 2;
        g_ring[k] = (int16_t)g64_r16(addr + i * 4);
        g_ring[k + 1] = (int16_t)g64_r16(addr + i * 4 + 2);
    }
}

// Called by the tick: keeps the game's volume options at what the host asked for.
void g64_audio_apply_volumes(void) {
    g64_w32(SFX_VOLUME, (uint32_t)(int32_t)(g_sfx * 160.0f + 0.5f));
    g64_w32(MUSIC_VOLUME, (uint32_t)(int32_t)(g_music * 160.0f + 0.5f));
    // The game ramps its master music volume toward the option slowly; when the host wants none, cut it now.
    if (g_music <= 0.0f) g64_w16(MUSIC_MASTER, 0);
}

void g64_audio_clear(void) { g_tail = g_head; }
GLOVER64_API uint32_t glover64_audio_sample_rate(void) { return g_rate; }
GLOVER64_API uint32_t glover64_audio_available(void) { return g_head - g_tail; }

GLOVER64_API uint32_t glover64_audio_read(int16_t* out, uint32_t max_frames) {
    uint32_t n = g_head - g_tail; if (n > max_frames) n = max_frames;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = (g_tail++ % RING) * 2;
        for (int c = 0; c < 2; c++) {
            float v = g_ring[k + c] * g_volume;
            out[i * 2 + c] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
    return n;
}

GLOVER64_API void glover64_set_volume(float volume) { g_volume = volume < 0 ? 0 : volume; }
GLOVER64_API void glover64_set_music_volume(float volume) { g_music = volume < 0 ? 0 : volume > 1 ? 1 : volume; }
GLOVER64_API void glover64_set_sfx_volume(float volume) { g_sfx = volume < 0 ? 0 : volume > 1 ? 1 : volume; }
GLOVER64_API uint32_t glover64_debug_audio_tasks(void) { return g_audio_tasks; }

// ---- which sounds the host hears ------------------------------------------------------------------------
// Glover lives in the game's hub while the host shows him somewhere else, so the hub's own sounds (water,
// portals, wind, other characters) must not be heard. Every positional sound whose emitter is not at Glover
// or his ball is dropped: the play functions return handle 0, which callers already treat as "not started".
#define OBJ_GLOVER 0x802902D8u
#define OBJ_BALL 0x8029F978u
#define NEAR_DIST 120.0f
void glover64_orig_func_80178134(uint8_t* rdram, recomp_context* ctx);
void glover64_orig_func_801783A8(uint8_t* rdram, recomp_context* ctx);

static int g_filter = 1;
void g64_audio_set_filter(int on) { g_filter = on; }
void g64_audio_set_quiet(int on) { g_quiet = on; }

static int near_obj(uint32_t pos, uint32_t obj) {
    float d2 = 0;
    for (int j = 0; j < 3; j++) { float d = g64_rf(pos + (uint32_t)j * 4) - g64_rf(obj + 0x34 + (uint32_t)j * 4); d2 += d * d; }
    return d2 < NEAR_DIST * NEAR_DIST;
}
static int filter_pos(recomp_context* ctx) {
    uint32_t pos = (uint32_t)ctx->r5;
    static int log = -1; if (log < 0) log = getenv("G64_SNDLOG") != NULL;
    if (log && pos) g64_log("sound %d at %.0f %.0f %.0f ptr %08X vol %d frame %u", (int)(int16_t)ctx->r4, g64_rf(pos), g64_rf(pos + 4), g64_rf(pos + 8), pos, (int)(int16_t)ctx->r6, g_g64.frame);
    if (!g_filter || !pos) return 1;
    return near_obj(pos, OBJ_GLOVER) || near_obj(pos, OBJ_BALL);
}
// A sound that is not Glover's is not started at all (a far position is not enough: sounds with a large
// radius are still heard at full volume from anywhere).
void func_80178134(uint8_t* rdram, recomp_context* ctx) { if (filter_pos(ctx)) glover64_orig_func_80178134(rdram, ctx); else ctx->r2 = 0; }
void func_801783A8(uint8_t* rdram, recomp_context* ctx) { if (filter_pos(ctx)) glover64_orig_func_801783A8(rdram, ctx); else ctx->r2 = 0; }

// Sounds without a position (menus, jingles). Logged with G64_SNDLOG.
void glover64_orig_func_801793DC(uint8_t* rdram, recomp_context* ctx);
void func_801793DC(uint8_t* rdram, recomp_context* ctx) {
    static int log = -1; if (log < 0) log = getenv("G64_SNDLOG") != NULL;
    if (log) g64_log("flat sound %d vol %d frame %u", (int)(int16_t)ctx->r4, (int)ctx->r5, g_g64.frame);
    glover64_orig_func_801793DC(rdram, ctx);
}

void glover64_orig_func_801C08E4(uint8_t* rdram, recomp_context* ctx);
void func_801C08E4(uint8_t* rdram, recomp_context* ctx) {
    static int log = -1; if (log < 0) log = getenv("G64_SNDLOG") != NULL;
    uint32_t ra = (uint32_t)ctx->r31;
    int id = (int)(int32_t)ctx->r4, vol = (int)(int32_t)ctx->r5;
    if (g_quiet) { ctx->r2 = 0; return; }   // booting: the title, menus and the hub's arrival jingle
    const char* mute = getenv("G64_MUTEFX");
    if (mute) { char key[16]; snprintf(key, sizeof key, ",%d,", id); char buf[256]; snprintf(buf, sizeof buf, ",%s,", mute); if (strstr(buf, key)) { ctx->r2 = 0; return; } }
    if (log) g64_log("effect %d cue %08X emitter-ish ra %08X", id, g64_r32(0x801EF490u), ra);
    glover64_orig_func_801C08E4(rdram, ctx);
    if (log) g64_log("effect %d vol %d from %08X handle %08X frame %u", id, vol, ra, (uint32_t)ctx->r2, g_g64.frame);
}

// Tracked sounds (loops attached to an object) restart themselves here whenever their handle is 0, so a
// dropped one would otherwise come back on the next update.
void glover64_orig_func_80178760(uint8_t* rdram, recomp_context* ctx);
void func_80178760(uint8_t* rdram, recomp_context* ctx) {
    uint32_t snd = (uint32_t)ctx->r4;
    if (g_filter && snd && g64_r32(snd) == 0) {
        uint32_t pos = g64_r32(snd + 0x14);
        if (pos && !near_obj(pos, OBJ_GLOVER) && !near_obj(pos, OBJ_BALL)) return;
    }
    glover64_orig_func_80178760(rdram, ctx);
}
