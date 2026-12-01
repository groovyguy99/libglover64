// Uses only the public API: create Glover over a flat host floor, walk him around with a camera-relative stick,
// press A (jump) and print his state.
// Usage: play_probe rom ticks   (env SCRIPT="t0-t1:sx:sy:btn,...", btn bit 1 A, 2 B, 4 Z; POWER=tick:id:dur)
#include "libglover64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
GLOVER64_API uint8_t glover64_debug_r8(uint32_t a);
GLOVER64_API uint32_t glover64_debug_r32(uint32_t a);
static float floor_h = 0;
static float ffloor(void* u, float x, float y, float z, float n[3], int* s) { (void)u; (void)x; (void)z; n[0] = 0; n[1] = 1; n[2] = 0; *s = 0; return y >= floor_h ? floor_h : -10000.0f; }
static float fceil(void* u, float x, float y, float z) { (void)u; (void)x; (void)y; (void)z; return 20000.0f; }
static int fwalls(void* u, float p[3], float r, float n[3]) {
    (void)u; // a wall at x = 300 facing -x
    if (p[0] + r > 300) { p[0] = 300 - r; n[0] = -1; n[1] = 0; n[2] = 0; return 1; }
    return 0;
}
static float fwater(void* u, float x, float z) { (void)u; (void)x; (void)z; return -10000.0f; }
static const Glover64Collision col = { ffloor, fceil, fwalls, fwater };
static void logf_(const char* m) { printf("%s\n", m); fflush(stdout); }
static uint8_t rom[16 << 20];
static float pos[GLOVER64_MAX_TRIANGLES * 9], nrm[GLOVER64_MAX_TRIANGLES * 9], colr[GLOVER64_MAX_TRIANGLES * 9], uv[GLOVER64_MAX_TRIANGLES * 6];
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    FILE* f = fopen(argv[1], "rb"); if (!f) return 1;
    size_t n = fread(rom, 1, sizeof rom, f); fclose(f);
    glover64_register_debug_print_function(logf_);
    if (!glover64_global_init(rom, n)) return 2;
    if (!getenv("LATECOL")) glover64_set_collision(&col, NULL);
    if (glover64_create(0, 0, 0) < 0) { printf("create failed\n"); return 3; }
    if (getenv("LATECOL")) glover64_set_collision(&col, NULL);
    static uint8_t part[GLOVER64_MAX_TRIANGLES]; static int16_t texi[GLOVER64_MAX_TRIANGLES];
    Glover64GeometryBuffers geo = { pos, nrm, colr, uv, NULL, part, 0, texi };
    int ticks = atoi(argv[2]);
    FILE* wav = getenv("WAV") ? fopen(getenv("WAV"), "wb") : NULL;
    if (getenv("MUSIC")) glover64_set_music_volume((float)atof(getenv("MUSIC")));
    if (getenv("SFX")) glover64_set_sfx_volume((float)atof(getenv("SFX")));
    static int16_t abuf[1 << 20]; uint32_t atotal = 0;
    if (wav) { uint8_t h[44] = {0}; fwrite(h, 1, 44, wav); }
    const char* sc = getenv("SCRIPT");
    for (int t = 0; t < ticks; t++) {
        Glover64Inputs in; memset(&in, 0, sizeof in);
        in.cam_look_x = 0; in.cam_look_z = 1;   // host camera looks along +z
        for (const char* s = sc; s && *s;) {
            int t0, t1, b; float sx, sy;
            if (sscanf(s, "%d-%d:%f:%f:%d", &t0, &t1, &sx, &sy, &b) == 5 && t >= t0 && t <= t1) {
                in.stick_x = sx; in.stick_y = sy; in.button_a = b & 1; in.button_b = (b >> 1) & 1; in.button_z = (b >> 2) & 1;
            }
            s = strchr(s, ','); if (s) s++;
        }
        if (getenv("POWER")) { int pt, id, d; if (sscanf(getenv("POWER"), "%d:%d:%d", &pt, &id, &d) == 3 && pt == t) glover64_powerup(0, id, d); }
        if (getenv("HURT")) { const char* h = getenv("HURT"); while (h && *h) { if (atoi(h) == t) glover64_hurt(0, 1); h = strchr(h, ','); if (h) h++; } }
        if (getenv("FORM")) { int pt, f; if (sscanf(getenv("FORM"), "%d:%d", &pt, &f) == 2 && pt == t) glover64_set_ball_form(0, f); }
        Glover64State st;
        glover64_tick(0, &in, &st, &geo);
        if (wav) { uint32_t got = glover64_audio_read(abuf, 1 << 19); fwrite(abuf, 4, got, wav); atotal += got; }
        if (t % (getenv("EVERY") ? atoi(getenv("EVERY")) : 10) == 0)
            { if (getenv("GF")) printf("gf %u ", glover64_debug_r32(0x80201004u)); printf("vol %08X %08X mv %08X ", glover64_debug_r32(0x801E65C0u), glover64_debug_r32(0x801E65C4u), glover64_debug_r32(0x801E7658u)); printf("t %d pos %.1f %.1f %.1f vel %.2f %.2f %.2f face %.2f ball %.1f %.1f %.1f act %d hp %d form %d tris %d\n", t,
                   st.position[0], st.position[1], st.position[2], st.velocity[0], st.velocity[1], st.velocity[2], st.face_angle,
                   st.ball_position[0], st.ball_position[1], st.ball_position[2], st.action, st.health, st.ball_form, geo.num_triangles); }
    }
    for (int who = 1; who <= 2; who++) {
        float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f}; int nt = 0;
        for (int i = 0; i < geo.num_triangles; i++) if (part[i] == who) { nt++; for (int k = 0; k < 9; k++) { float v = pos[i * 9 + k]; if (v < mn[k % 3]) mn[k % 3] = v; if (v > mx[k % 3]) mx[k % 3] = v; } }
        printf("bbox part %d tris %d x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f\n", who, nt, mn[0], mx[0], mn[1], mx[1], mn[2], mx[2]);
    }
    { int ntex = 0; for (int i = 0; i < geo.num_triangles; i++) if (texi[i] >= 0) ntex++; printf("textured tris %d of %d, textures %d\n", ntex, geo.num_triangles, glover64_texture_count()); }
    if (wav) {
        uint32_t rate = glover64_audio_sample_rate(), bytes = atotal * 4;
        int peak = 0; fseek(wav, 44, SEEK_SET);
        uint8_t h[44] = {'R','I','F','F'}; uint32_t v;
        v = 36 + bytes; memcpy(h + 4, &v, 4); memcpy(h + 8, "WAVEfmt ", 8); v = 16; memcpy(h + 16, &v, 4);
        uint16_t w = 1; memcpy(h + 20, &w, 2); w = 2; memcpy(h + 22, &w, 2); memcpy(h + 24, &rate, 4); v = rate * 4; memcpy(h + 28, &v, 4);
        w = 4; memcpy(h + 32, &w, 2); w = 16; memcpy(h + 34, &w, 2); memcpy(h + 36, "data", 4); memcpy(h + 40, &bytes, 4);
        fseek(wav, 0, SEEK_SET); fwrite(h, 1, 44, wav); fclose(wav);
        printf("audio %u frames at %u Hz (%.1f s)\n", atotal, rate, atotal / (double)rate); (void)peak;
    }
    return 0;
}
