// Device hooks for RSP tasks, plus a debug view: the last graphics task's display list can be
// rasterized on the CPU into a 320x240 image (glover64_debug_frame) to see what the game is drawing.
#include "glover64_gfx.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

static uint32_t g_gfx_tasks;
static uint32_t g_last_dl, g_dls[4];
void g64_gfx_task(uint32_t task) {
    g_gfx_tasks++;
    g_last_dl = g64_r32(task + 0x30);  // OSTask data_ptr: the display list
    memmove(g_dls + 1, g_dls, sizeof g_dls - sizeof g_dls[0]); g_dls[0] = g_last_dl;
    void g64_render_task_submitted(uint32_t dl); g64_render_task_submitted(g_last_dl);
}
uint32_t glover64_debug_audio_tasks(void);
GLOVER64_API uint32_t glover64_debug_task_counts(int audio) { return audio ? glover64_debug_audio_tasks() : g_gfx_tasks; }

// ---- debug rasterizer -------------------------------------------------------------------------------------
#define FW 320
#define FH 240
static uint8_t* g_fb;
static float g_zb[FW * FH];
static uint8_t g_tex[256 * 256 * 4];
static int g_tex_gen = -1, g_tw, g_th;

static void raster_tri(G64DlSink* sink, const G64DlState* s, const G64Vtx* v[3]) {
    float sx[3], sy[3], sz[3], w[3];
    for (int i = 0; i < 3; i++) {
        if (v[i]->clip[3] <= 0.01f) return;
        w[i] = v[i]->clip[3];
        sx[i] = (v[i]->clip[0] / w[i] * 0.5f + 0.5f) * FW;
        sy[i] = (0.5f - v[i]->clip[1] / w[i] * 0.5f) * FH;
        sz[i] = v[i]->clip[2] / w[i];
    }
    if (s->tex.valid && s->tex.gen != g_tex_gen) {
        g_tex_gen = s->tex.gen; g_tw = s->tex.w; g_th = s->tex.h;
        g64_decode_tile(&s->tex.tile, g_tw, g_th, g_tex);
    }
    int textured = s->tex.valid && s->comb_tex;
    float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
    if (fabsf(area) < 1e-6f) return;
    int x0 = (int)floorf(fminf(sx[0], fminf(sx[1], sx[2]))), x1 = (int)ceilf(fmaxf(sx[0], fmaxf(sx[1], sx[2])));
    int y0 = (int)floorf(fminf(sy[0], fminf(sy[1], sy[2]))), y1 = (int)ceilf(fmaxf(sy[0], fmaxf(sy[1], sy[2])));
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > FW - 1) x1 = FW - 1; if (y1 > FH - 1) y1 = FH - 1;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float px = x + 0.5f, py = y + 0.5f;
        float b0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
        float b1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
        float b2 = 1 - b0 - b1;
        if (b0 < 0 || b1 < 0 || b2 < 0) continue;
        float z = b0 * sz[0] + b1 * sz[1] + b2 * sz[2];
        if (z >= g_zb[y * FW + x]) continue;
        float c[4];
        for (int k = 0; k < 4; k++) c[k] = b0 * v[0]->col[k] + b1 * v[1]->col[k] + b2 * v[2]->col[k];
        if (!s->comb_shade) for (int k = 0; k < 4; k++) c[k] = 1;
        if (s->comb_prim) for (int k = 0; k < 4; k++) c[k] *= s->prim[k];
        if (textured) {
            // perspective-correct texture coordinates
            float iw = b0 / w[0] + b1 / w[1] + b2 / w[2];
            float ss = (b0 * v[0]->s / w[0] + b1 * v[1]->s / w[1] + b2 * v[2]->s / w[2]) / iw;
            float tt = (b0 * v[0]->t / w[0] + b1 * v[1]->t / w[1] + b2 * v[2]->t / w[2]) / iw;
            float u = ss * s->tex_scale_s / 32.0f - s->tex.uls, vv = tt * s->tex_scale_t / 32.0f - s->tex.ult;
            int iu = (int)floorf(u), iv = (int)floorf(vv);
            iu = ((iu % g_tw) + g_tw) % g_tw; iv = ((iv % g_th) + g_th) % g_th;
            const uint8_t* t = g_tex + (iv * g_tw + iu) * 4;
            if (t[3] < 40) continue;
            for (int k = 0; k < 3; k++) c[k] *= t[k] / 255.0f;
        }
        g_zb[y * FW + x] = z;
        uint8_t* o = g_fb + (y * FW + x) * 4;
        for (int k = 0; k < 3; k++) o[k] = (uint8_t)(fminf(c[k], 1) * 255);
        o[3] = 255;
    }
}

GLOVER64_API int glover64_debug_frame_n(uint8_t* rgba_out, int back);
GLOVER64_API int glover64_debug_frame(uint8_t* rgba_out) { return glover64_debug_frame_n(rgba_out, 0); }
GLOVER64_API int glover64_debug_frame_n(uint8_t* rgba_out, int back) {
    if (back < 0 || back > 3 || !g_dls[back]) return 0;
    uint32_t dl = g_dls[back];
    g_fb = rgba_out;
    memset(rgba_out, 0, FW * FH * 4);
    for (int i = 0; i < FW * FH; i++) g_zb[i] = 1e30f;
    g64_dl_reset(); g_tex_gen = -1;
    G64DlSink sink = { raster_tri, NULL, 0, NULL };
    g64_dl_run(&sink, g64_seg_addr(dl), 0);
    return g64_dl_state()->cmds;
}
GLOVER64_API uint32_t glover64_debug_last_dl(void) { return g_last_dl; }
