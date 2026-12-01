// Character capture. The game draws every object with func_801437E4, appending commands at the display-list
// head D_80202240. The wrapper below records the command range written for Glover (D_802902D8) and his ball
// (D_8029F978). The frame display list is later interpreted on the CPU and only triangles produced inside one
// of those ranges are kept. The game multiplies the camera into every modelview, so the camera matrix in
// effect when Glover's range starts is inverted to bring the triangles back to world space.
#include "glover64_gfx.h"
#include "libglover64.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

#define GFX_HEAD 0x80202240u
#define OBJ_GLOVER 0x802902D8u
#define OBJ_BALL 0x8029F978u

typedef struct { uint32_t start, end; int who; } Range;
static Range g_ranges[16]; static int g_nranges;
static int g_mtxlog = -1;

// The frame is sent as several tasks from one buffer (clear, scene, overlays). Ranges stay valid until the game
// starts recording the next frame's objects; the scene task is the latest task that starts at or before them.
static uint32_t g_task_dls[8]; static int g_submitted;
void g64_render_task_submitted(uint32_t dl) {
    memmove(g_task_dls + 1, g_task_dls, sizeof g_task_dls - sizeof g_task_dls[0]);
    g_task_dls[0] = dl | 0x80000000u;
    g_submitted = 1;
}
static void range_add(Range r) {
    if (g_submitted) { g_nranges = 0; g_submitted = 0; }
    if (g_nranges < 16) g_ranges[g_nranges++] = r;
}
static uint32_t frame_dl_for_ranges(void) {
    if (!g_nranges) return 0;
    uint32_t best = 0;
    for (int i = 0; i < 8; i++) if (g_task_dls[i] && g_task_dls[i] <= g_ranges[0].start && g_task_dls[i] > best) best = g_task_dls[i];
    return best;
}

void glover64_orig_func_801437E4(uint8_t* rdram, recomp_context* ctx);
static float g_draw_origin[3];
void func_801437E4(uint8_t* rdram, recomp_context* ctx) {
    uint32_t obj = (uint32_t)ctx->r4;
    int who = obj == OBJ_GLOVER ? 1 : obj == OBJ_BALL ? 2 : 0;
    uint32_t start = g64_r32(GFX_HEAD);
    // Glover and his ball are always drawn: the game's distance check against its own camera (D_801EC866
    // bypasses it) would otherwise drop them when that camera is far away or behind the host's level.
    const uint8_t no_cull = g64_r8(0x801EC866u);
    if (who) g64_w8(0x801EC866u, 1);
    glover64_orig_func_801437E4(rdram, ctx);
    if (who) g64_w8(0x801EC866u, no_cull);
    if (who) {
        uint32_t end = g64_r32(GFX_HEAD);
        if (end > start) range_add((Range){ start | 0x80000000u, end | 0x80000000u, who });
        // Glover's position as he is drawn: output is relative to it. Reading it later is wrong when the
        // world has been recentred since this frame was recorded.
        if (who == 1) for (int j = 0; j < 3; j++) g_draw_origin[j] = g64_rf(OBJ_GLOVER + 0x34 + (uint32_t)j * 4);
    }
}

// ---- texture atlas -----------------------------------------------------------------------------------------
typedef struct { uint32_t hash; uint16_t x, y, w, h; uint8_t cms, cmt; } AtlasEntry;
static uint8_t g_atlas[GLOVER64_TEXTURE_WIDTH * GLOVER64_TEXTURE_HEIGHT * 4];
static AtlasEntry g_entries[256];
static int g_entry_count, g_shelf_x, g_shelf_y, g_shelf_h, g_atlas_gen;
static void atlas_reset(void) {
    memset(g_atlas, 0, sizeof g_atlas);
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) memset(g_atlas + (y * GLOVER64_TEXTURE_WIDTH + x) * 4, 0xFF, 4);
    g_entry_count = 0; g_shelf_x = 6; g_shelf_y = 0; g_shelf_h = 4; g_atlas_gen++;
}
static const AtlasEntry* atlas_add(uint32_t hash, int w, int h, const uint8_t* rgba) {
    for (int i = 0; i < g_entry_count; i++)
        if (g_entries[i].hash == hash && g_entries[i].w == w && g_entries[i].h == h) return &g_entries[i];
    if (g_entry_count >= 256) return NULL;
    int pw = w + 2, ph = h + 2;  // 1px clamp border
    if (g_shelf_x + pw > GLOVER64_TEXTURE_WIDTH) { g_shelf_x = 0; g_shelf_y += g_shelf_h; g_shelf_h = 0; }
    if (g_shelf_y + ph > GLOVER64_TEXTURE_HEIGHT) return NULL;
    AtlasEntry* e = &g_entries[g_entry_count++];
    e->hash = hash; e->w = (uint16_t)w; e->h = (uint16_t)h;
    e->x = (uint16_t)(g_shelf_x + 1); e->y = (uint16_t)(g_shelf_y + 1);
    for (int y = -1; y <= h; y++) for (int x = -1; x <= w; x++) {
        int sx = x < 0 ? 0 : x >= w ? w - 1 : x, sy = y < 0 ? 0 : y >= h ? h - 1 : y;
        memcpy(g_atlas + ((e->y + y) * GLOVER64_TEXTURE_WIDTH + e->x + x) * 4, rgba + (sy * w + sx) * 4, 4);
    }
    g_shelf_x += pw; if (ph > g_shelf_h) g_shelf_h = ph;
    g_atlas_gen++;
    return e;
}
GLOVER64_API const uint8_t* glover64_texture_atlas(int* generation) { if (generation) *generation = g_atlas_gen; return g_atlas; }
GLOVER64_API int glover64_texture_count(void) { return g_entry_count; }
GLOVER64_API int glover64_texture_info(int index, Glover64TextureInfo* info) {
    if (index < 0 || index >= g_entry_count || !info) return 0;
    const AtlasEntry* e = &g_entries[index];
    info->atlas_x = e->x; info->atlas_y = e->y; info->width = e->w; info->height = e->h;
    info->wrap_s = e->cms; info->wrap_t = e->cmt; info->hash = e->hash;
    return 1;
}

// ---- interpretation -----------------------------------------------------------------------------------
typedef struct {
    uint32_t last[20]; int who, have_view;
    float inv_view[16];   // eye space -> world
    float origin[3];      // Glover's position: output is relative to it
    Glover64GeometryBuffers* out;
    int tex_gen, tex_alpha; const AtlasEntry* tex;
} CapState;

static void affine_inverse(const float* m, float* o) {
    // row vectors: p' = p * M, rotation in rows 0..2, translation in row 3
    float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    float det = a * A + b * B + c * C; if (fabsf(det) < 1e-12f) det = 1e-12f;
    float r[9] = { A / det, -(b * i - c * h) / det, (b * f - c * e) / det,
                   B / det, (a * i - c * g) / det, -(a * f - c * d) / det,
                   C / det, -(a * h - b * g) / det, (a * e - b * d) / det };
    memset(o, 0, 64);
    for (int row = 0; row < 3; row++) for (int col = 0; col < 3; col++) o[row * 4 + col] = r[row * 3 + col];
    for (int col = 0; col < 3; col++) o[12 + col] = -(m[12] * r[col] + m[13] * r[3 + col] + m[14] * r[6 + col]);
    o[15] = 1;
}
static int in_range(uint32_t a) {
    for (int i = 0; i < g_nranges; i++) if (a >= g_ranges[i].start && a < g_ranges[i].end) return g_ranges[i].who;
    return 0;
}
static int cap_cmd(G64DlSink* sink, G64DlState* s, uint32_t addr, uint32_t hi, uint32_t lo, int depth) {
    CapState* c = (CapState*)sink->user;
    if (depth < 20) c->last[depth] = addr;
    c->who = 0;
    for (int d = 0; d <= depth && d < 20; d++) { int w = in_range(c->last[d] | 0x80000000u); if (w) { c->who = w; break; } }
    if (c->who && !c->have_view) { affine_inverse(s->mv, c->inv_view); c->have_view = 1; }
    if (g_mtxlog > 1 && c->who) g64_log("  d%d %08X: %08X %08X", depth, addr, hi, lo);
    return 0;
}
static void cap_tri(G64DlSink* sink, const G64DlState* s, const G64Vtx* v[3]) {
    CapState* c = (CapState*)sink->user;
    Glover64GeometryBuffers* out = c->out;
    if (!c->who || !out || out->num_triangles >= GLOVER64_MAX_TRIANGLES) return;
    int textured = s->tex.valid && s->comb_tex;
    if (textured && (s->tex.gen != c->tex_gen || s->comb_tex_alpha != c->tex_alpha)) {
        c->tex_alpha = s->comb_tex_alpha;
        static uint8_t buf[256 * 256 * 4];
        c->tex_gen = s->tex.gen;
        c->tex = NULL;
        if (s->tex.w > 0 && s->tex.h > 0 && s->tex.w <= 256 && s->tex.h <= 256) {
            uint32_t hash = g64_decode_tile(&s->tex.tile, s->tex.w, s->tex.h, buf) ^ (uint32_t)(s->tex.w * 131 + s->tex.h);
            // Texel alpha only matters when the alpha combiner reads it; otherwise the texture is opaque.
            if (!s->comb_tex_alpha) { for (int i = 0; i < s->tex.w * s->tex.h; i++) buf[i * 4 + 3] = 255; hash ^= 0x5A5A5A5Au; }
            AtlasEntry* e = (AtlasEntry*)atlas_add(hash, s->tex.w, s->tex.h, buf);
            if (e) { e->cms = (uint8_t)s->tex.cms; e->cmt = (uint8_t)s->tex.cmt; }
            c->tex = e;
        }
    }
    const AtlasEntry* tex = textured ? c->tex : NULL;
    float u[3], vv[3];
    for (int k = 0; k < 3; k++) {
        u[k] = v[k]->s * s->tex_scale_s / 32.0f - s->tex.uls;
        vv[k] = v[k]->t * s->tex_scale_t / 32.0f - s->tex.ult;
    }
    if (tex) {
        // Move the triangle to the first repeat where the sampler wraps (period w) or mirrors (2w).
        float mu = fminf(u[0], fminf(u[1], u[2])), mv = fminf(vv[0], fminf(vv[1], vv[2]));
        float pu = (tex->cms & 2) ? 0 : (tex->cms & 1) ? 2.0f * tex->w : (float)tex->w;
        float pv = (tex->cmt & 2) ? 0 : (tex->cmt & 1) ? 2.0f * tex->h : (float)tex->h;
        float ou = pu > 0 ? floorf(mu / pu) * pu : 0, ov = pv > 0 ? floorf(mv / pv) * pv : 0;
        for (int k = 0; k < 3; k++) { u[k] -= ou; vv[k] -= ov; }
    }
    int n = out->num_triangles;
    const float* M = c->inv_view;
    for (int k = 0; k < 3; k++) {
        const G64Vtx* p = v[k];
        int o = (n * 3 + k) * 3;
        for (int j = 0; j < 3; j++) {
            out->position[o + j] = p->pos[0] * M[j] + p->pos[1] * M[4 + j] + p->pos[2] * M[8 + j] + M[12 + j] - c->origin[j];
            out->normal[o + j] = p->nrm[0] * M[j] + p->nrm[1] * M[4 + j] + p->nrm[2] * M[8 + j];
        }
        // Lit surfaces get neutral white light from above instead of the level's own (often tinted) lights, so
        // Glover keeps his colours in any host. Unlit surfaces keep their vertex colours.
        float shade[3] = { p->col[0], p->col[1], p->col[2] };
        if (s->geom_mode & 0x00020000u) {
            float* nw = &out->normal[o];
            float l = sqrtf(nw[0] * nw[0] + nw[1] * nw[1] + nw[2] * nw[2]); if (l < 1e-6f) l = 1;
            float d = (nw[0] * 0.30f + nw[1] * 0.85f + nw[2] * 0.43f) / l;
            float lit = 0.62f + 0.38f * (d > 0 ? d : 0);
            shade[0] = shade[1] = shade[2] = lit;
        }
        for (int j = 0; j < 3; j++)
            out->color[o + j] = (s->comb_shade ? shade[j] : 1.0f) * (s->comb_prim ? s->prim[j] : 1.0f) * (s->comb_env ? s->env[j] : 1.0f);
        if (out->alpha) out->alpha[n * 3 + k] = (s->comb_shade ? p->col[3] : 1.0f) * (s->comb_prim ? s->prim[3] : 1.0f);
        int uo = (n * 3 + k) * 2;
        if (tex) {
            float uu = fminf(fmaxf(u[k], 0), (float)tex->w), vq = fminf(fmaxf(vv[k], 0), (float)tex->h);
            out->uv[uo] = (tex->x + uu) / GLOVER64_TEXTURE_WIDTH;
            out->uv[uo + 1] = (tex->y + vq) / GLOVER64_TEXTURE_HEIGHT;
        } else {
            out->uv[uo] = 2.0f / GLOVER64_TEXTURE_WIDTH; out->uv[uo + 1] = 2.0f / GLOVER64_TEXTURE_HEIGHT;
        }
    }
    if (out->part) out->part[n] = (uint8_t)c->who;
    if (out->tex_index) out->tex_index[n] = (int16_t)(tex ? (int)(tex - g_entries) : -1);
    if (g_mtxlog > 0 && n % 40 == 0)
        g64_log("tri %d who %d geom %08X prim %.2f %.2f %.2f env %.2f %.2f %.2f amb %.2f %.2f %.2f l0 %.2f %.2f %.2f nl %d comb p%d e%d s%d t%d tex %dx%d",
                n, c->who, s->geom_mode, s->prim[0], s->prim[1], s->prim[2], s->env[0], s->env[1], s->env[2], s->amb[0], s->amb[1], s->amb[2],
                s->lcol[0][0], s->lcol[0][1], s->lcol[0][2], s->num_lights, s->comb_prim, s->comb_env, s->comb_shade, s->comb_tex, s->tex.w, s->tex.h);
    out->num_triangles++;
}

// Interprets the last captured frame into out. Positions are relative to Glover's position in his world.
int g64_render_capture(Glover64GeometryBuffers* out) {
    if (g_mtxlog < 0) g_mtxlog = getenv("G64_MTXLOG") ? atoi(getenv("G64_MTXLOG")) : 0;
    // When the game skipped its draw for this update (it does when it runs late), the buffers keep the last pose
    // so Glover does not vanish for a frame. This assumes the host passes the same buffers each tick.
    static Glover64GeometryBuffers* last_out; static uint32_t last_count;
    const uint32_t keep = out == last_out ? last_count : 0;
    out->num_triangles = 0;
    uint32_t frame_dl = frame_dl_for_ranges();
    if (!frame_dl) { out->num_triangles = keep; return (int)keep; }
    static CapState c; memset(&c, 0, sizeof c);
    c.out = out; c.tex_gen = -1;
    for (int j = 0; j < 3; j++) c.origin[j] = g_draw_origin[j];
    G64DlSink sink = { cap_tri, cap_cmd, 0, &c };
    g64_dl_reset();
    g64_dl_run(&sink, g64_seg_addr(frame_dl), 0);
    if (g_mtxlog) g64_log("capture: %d ranges, %d tris, frame dl %08X, %d textures", g_nranges, out->num_triangles, frame_dl, g_entry_count);
    // Nothing usable of Glover's was found in this frame (its display list was already being reused): keep the last pose.
    if (out->num_triangles == 0) { if (g_mtxlog || getenv("G64_EMPTYLOG")) g64_log("empty capture: %d ranges, kept %u", g_nranges, keep); out->num_triangles = keep; }
    last_out = out; last_count = out->num_triangles;
    return out->num_triangles;
}
void g64_render_init(void) { atlas_reset(); }

// Debug: capture into internal buffers (tests).
GLOVER64_API int glover64_debug_capture(Glover64GeometryBuffers* out) {
    static int init; if (!init) { init = 1; atlas_reset(); }
    return g64_render_capture(out);
}
