// Record an animation clip of Glover and his ball for preview cards:
//   clip_dump <rom> <out.clip> <warm ticks> <record ticks> <stick_y>
// He stands on a flat floor at y = 0. Each frame is his and the ball's triangles relative to his feet, turned
// so he faces +Z. Format (little endian), as librayman64/liblink64's clip_dump:
//   "CLIP" u32 ntex, ntex x {u16 w,h, u8 wrap_s,wrap_t, w*h RGBA}, u32 nframes,
//   nframes x {u32 ntris, ntris x {i16 tex, 3 x {f32 pos[3], col[3], st[2]}}}
#include "libglover64.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static uint8_t* slurp(const char* p, size_t* n) {
    FILE* f = fopen(p, "rb"); if (!f) { printf("cannot open %s\n", p); exit(1); }
    fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t* b = malloc(*n); fread(b, 1, *n, f); fclose(f); return b;
}
static void lg(const char* m) { (void)m; }
static float floor_q(void* u, float x, float y, float z, float n[3], int* s) { (void)u; (void)x; (void)y; (void)z; n[0] = 0; n[1] = 1; n[2] = 0; *s = 0; return 0.f; }
static float ceil_q(void* u, float x, float y, float z) { (void)u; (void)x; (void)y; (void)z; return 20000.f; }
static int walls_q(void* u, float p[3], float r, float n[3]) { (void)u; (void)p; (void)r; (void)n; return 0; }
static float water_q(void* u, float x, float z) { (void)u; (void)x; (void)z; return -10000.f; }
int main(int argc, char** argv) {
    if (argc < 6) { printf("usage: clip_dump rom out warm record stick_y\n"); return 1; }
    size_t rn;
    uint8_t* rom = slurp(argv[1], &rn);
    glover64_register_debug_print_function(lg);
    if (!glover64_global_init(rom, rn)) return 1;
    if (glover64_create(0, 13, 0) < 0) return 1;
    static const Glover64Collision col_cb = { floor_q, ceil_q, walls_q, water_q };
    glover64_set_collision(&col_cb, NULL);
    glover64_set_position(0, 0, 13, 0);
    static float pos[GLOVER64_MAX_TRIANGLES * 9], nrm[GLOVER64_MAX_TRIANGLES * 9], col[GLOVER64_MAX_TRIANGLES * 9], uv[GLOVER64_MAX_TRIANGLES * 6];
    static int16_t ti[GLOVER64_MAX_TRIANGLES]; static uint8_t part[GLOVER64_MAX_TRIANGLES];
    Glover64GeometryBuffers g = {0};
    g.position = pos; g.normal = nrm; g.color = col; g.uv = uv; g.tex_index = ti; g.part = part;
    Glover64Inputs in = {0}; Glover64State s = {0};
    int warm = atoi(argv[3]), rec = atoi(argv[4]); float sy = (float)atof(argv[5]);
    in.cam_look_z = 1;
    for (int i = 0; i < warm; i++) { in.stick_y = sy; glover64_tick(0, &in, &s, &g); }
    typedef struct { uint32_t n; int16_t* t; float* v; } Frame;
    Frame* fr = calloc((size_t)rec, sizeof(Frame));
    for (int i = 0; i < rec; i++) {
        in.stick_y = sy;
        glover64_tick(0, &in, &s, &g);
        const float a = s.face_angle, ca = cosf(a), sa = sinf(a);
        // BALLAT="x,y,z" (card space: +Z his front, +X his left) poses the ball there for the picture; without it
        // the ball is shown only while it is close to him (a card is framed on everything it draws)
        float bc[3] = {0, 0, 0}; int nb = 0; float bt[3];
        const int ball_at = getenv("BALLAT") && sscanf(getenv("BALLAT"), "%f,%f,%f", &bt[0], &bt[1], &bt[2]) == 3;
        for (uint32_t t = 0; t < (uint32_t)g.num_triangles; t++)
            if (part[t] == 2) for (int k = 0; k < 9; k++) { bc[k % 3] += pos[t * 9 + k]; if (k % 3 == 0) nb++; }
        if (nb) for (int k = 0; k < 3; k++) bc[k] /= (float)nb;
        float mv[3] = {0, 0, 0};
        if (ball_at && nb) {
            const float wx = bt[0] * ca + bt[2] * sa, wz = -bt[0] * sa + bt[2] * ca;   // card -> world (inverse turn)
            mv[0] = wx - bc[0]; mv[1] = bt[1] - 12.5f - bc[1]; mv[2] = wz - bc[2];
        }
        uint32_t n = 0;
        for (uint32_t t = 0; t < (uint32_t)g.num_triangles; t++) {
            if (part[t] == 2 && ball_at) for (int k = 0; k < 9; k++) pos[t * 9 + k] += mv[k % 3];
            else if (part[t] == 2 && pos[t * 9] * pos[t * 9] + pos[t * 9 + 2] * pos[t * 9 + 2] > 30.f * 30.f) continue;
            if (n != t) {
                ti[n] = ti[t];
                for (int k = 0; k < 9; k++) { pos[n * 9 + k] = pos[t * 9 + k]; col[n * 9 + k] = col[t * 9 + k]; }
                for (int k = 0; k < 6; k++) uv[n * 6 + k] = uv[t * 6 + k];
            }
            n++;
        }
        if (getenv("DBGF") && atoi(getenv("DBGF")) == i) {
            int c1 = 0, c2 = 0; for (int t = 0; t < g.num_triangles; t++) { if (part[t] == 2) c2++; else c1++; }
            printf("frame %d: glover %d ball %d kept %u glover %.1f %.1f %.1f ball %.1f %.1f %.1f\n", i, c1, c2, n, s.position[0], s.position[1], s.position[2], s.ball_position[0], s.ball_position[1], s.ball_position[2]);
            for (uint32_t t = 0; t < n; t += 40) printf("  tri %u v %.1f %.1f %.1f\n", t, pos[t * 9], pos[t * 9 + 1], pos[t * 9 + 2]);
        }
        fr[i].n = n; fr[i].t = malloc(n * 2 + 2); fr[i].v = malloc(n * 3 * 8 * 4 + 4);
        for (uint32_t t = 0; t < n; t++) {
            fr[i].t[t] = ti[t];
            Glover64TextureInfo x = {0};
            const int has = ti[t] >= 0 && glover64_texture_info(ti[t], &x);
            for (int k = 0; k < 3; k++) {
                // geometry is relative to Glover's centre already; his feet are 12.5 below it
                const float* p = pos + (t * 3 + k) * 3;
                float px = p[0], py = p[1] + 12.5f, pz = p[2];
                float* o = fr[i].v + (t * 3 + k) * 8;
                o[0] = px * ca - pz * sa; o[1] = py; o[2] = px * sa + pz * ca;
                o[3] = col[(t * 3 + k) * 3]; o[4] = col[(t * 3 + k) * 3 + 1]; o[5] = col[(t * 3 + k) * 3 + 2];
                o[6] = has ? uv[(t * 3 + k) * 2] * GLOVER64_TEXTURE_WIDTH - x.atlas_x : 0;
                o[7] = has ? uv[(t * 3 + k) * 2 + 1] * GLOVER64_TEXTURE_HEIGHT - x.atlas_y : 0;
            }
        }
    }
    FILE* f = fopen(argv[2], "wb");
    fwrite("CLIP", 1, 4, f);
    int gen; const uint8_t* at = glover64_texture_atlas(&gen);
    uint32_t nt = (uint32_t)glover64_texture_count(); fwrite(&nt, 4, 1, f);
    for (uint32_t t = 0; t < nt; t++) {
        Glover64TextureInfo x; glover64_texture_info((int)t, &x);
        uint16_t w = x.width, h = x.height; uint8_t ws = x.wrap_s, wt = x.wrap_t;
        fwrite(&w, 2, 1, f); fwrite(&h, 2, 1, f); fwrite(&ws, 1, 1, f); fwrite(&wt, 1, 1, f);
        for (int y = 0; y < h; y++) fwrite(at + ((size_t)(x.atlas_y + y) * GLOVER64_TEXTURE_WIDTH + x.atlas_x) * 4, 4, w, f);
    }
    uint32_t nf = (uint32_t)rec; fwrite(&nf, 4, 1, f);
    for (int i = 0; i < rec; i++) {
        fwrite(&fr[i].n, 4, 1, f);
        for (uint32_t t = 0; t < fr[i].n; t++) { fwrite(&fr[i].t[t], 2, 1, f); fwrite(fr[i].v + t * 24, 4, 24, f); }
    }
    fclose(f);
    printf("wrote %d frames, %u textures, last %d tris, pos %.2f %.2f %.2f act %d\n", rec, nt, g.num_triangles, s.position[0], s.position[1], s.position[2], s.action);
    return 0;
}
