// F3DEX display list interpreter shared by the debug frame view and Glover's geometry capture.
//
// g64_dl_run walks a list with the full RSP state (matrix stack, projection, vertex buffer, tiles, an
// emulated 4 KB TMEM) and hands every triangle to a callback with its eye-space vertices, clip-space
// vertices, colours and texture. The debug view rasterizes them into a 320x240 image; the capture in
// glover64_render.c keeps the ones that belong to Glover and his ball.
#include "glover64_gfx.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint8_t g_tmem[4096];
static uint32_t g_tlut;  // othermode H text_lut bits: 0 none, 0x8000 RGBA16, 0xC000 IA16
static G64Tile g_tiles[8];
static uint32_t g_timg_addr; static uint8_t g_timg_siz; static uint16_t g_timg_w;
static uint32_t g_segments[16];
static G64DlState S;

uint32_t g64_seg_addr(uint32_t a) {
    uint32_t s = (a >> 24) & 0x0F;
    if (a >= 0x80000000u) return a & 0x80FFFFFFu;
    return 0x80000000u | ((g_segments[s] + (a & 0x00FFFFFF)) & 0x00FFFFFF);
}

static void load_block(int tile, uint32_t lrs, uint32_t dxt) {
    G64Tile* t = &g_tiles[tile];
    uint32_t bytes = ((lrs + 1) << g_timg_siz) >> 1;
    if (g_timg_siz == 3) bytes = (lrs + 1) * 4;
    uint32_t dst = t->tmem * 8;
    for (uint32_t i = 0; i < bytes && dst + i < 4096; i++) {
        uint32_t word = i / 8, line = dxt ? (word * dxt) >> 11 : 0;
        uint32_t d = dst + i;
        if (line & 1) d ^= 4;  // odd lines are stored 32-bit swapped
        if (d < 4096) g_tmem[d] = g64_r8(g_timg_addr + i);
    }
}
static void load_tile(int tile, uint32_t uls, uint32_t ult, uint32_t lrs, uint32_t lrt) {
    G64Tile* t = &g_tiles[tile];
    uint32_t x0 = uls >> 2, y0 = ult >> 2, x1 = lrs >> 2, y1 = lrt >> 2;
    uint32_t bpp = g_timg_siz == 3 ? 4 : (1u << g_timg_siz) >> 1;   // bytes per texel (4-bit loads as 8-bit)
    if (g_timg_siz == 0) bpp = 1;
    uint32_t rowbytes = (x1 - x0 + 1) * bpp;
    for (uint32_t y = y0; y <= y1; y++) for (uint32_t i = 0; i < rowbytes; i++) {
        uint32_t d = t->tmem * 8 + (y - y0) * t->line * 8 + i;
        if ((y - y0) & 1) d ^= 4;
        if (d < 4096) g_tmem[d] = g64_r8(g_timg_addr + (y * g_timg_w + x0) * bpp + i);
    }
}
static void load_tlut(int tile, uint32_t count) {
    G64Tile* t = &g_tiles[tile];
    for (uint32_t i = 0; i < (count + 1) * 2; i++) {
        uint32_t d = t->tmem * 8 + i;
        if (d < 4096) g_tmem[d] = g64_r8(g_timg_addr + i);
    }
}

static uint32_t c5to8(uint32_t v) { return (v << 3) | (v >> 2); }
static void rgba16(uint16_t c, uint8_t* o) { o[0] = c5to8(c >> 11); o[1] = c5to8((c >> 6) & 31); o[2] = c5to8((c >> 1) & 31); o[3] = (c & 1) ? 255 : 0; }

static void pal_color(uint16_t c, uint8_t* o) {
    if (g_tlut == 0xC000u) { o[0] = o[1] = o[2] = c >> 8; o[3] = c & 255; } else rgba16(c, o);
}
uint32_t g64_decode_tile(const G64Tile* t, int w, int h, uint8_t* out) {
    uint32_t hash = 2166136261u;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint32_t rowb = t->tmem * 8 + y * t->line * 8;
        uint8_t* o = out + (y * w + x) * 4;
        uint32_t sw = (y & 1) ? 4 : 0;
        uint8_t px[4] = { 255, 255, 255, 255 };
        switch (t->siz) {
        case 0: {
            uint8_t b = g_tmem[((rowb + x / 2) ^ sw) & 4095];
            uint8_t v = (x & 1) ? (b & 15) : (b >> 4);
            if (t->fmt == 2 || g_tlut) { uint32_t p = 0x800 + t->pal * 32 + v * 2; pal_color((uint16_t)((g_tmem[p & 4095] << 8) | g_tmem[(p + 1) & 4095]), px); }
            else if (t->fmt == 3) { uint8_t i = (v >> 1) * 255 / 7; px[0] = px[1] = px[2] = i; px[3] = (v & 1) ? 255 : 0; }
            else { uint8_t i = v * 17; px[0] = px[1] = px[2] = px[3] = i; }
            break; }
        case 1: {
            uint8_t v = g_tmem[((rowb + x) ^ sw) & 4095];
            if (t->fmt == 2 || g_tlut) { uint32_t p = 0x800 + v * 2; pal_color((uint16_t)((g_tmem[p & 4095] << 8) | g_tmem[(p + 1) & 4095]), px); }
            else if (t->fmt == 3) { px[0] = px[1] = px[2] = (v >> 4) * 17; px[3] = (v & 15) * 17; }
            else { px[0] = px[1] = px[2] = px[3] = v; }
            break; }
        case 2: {
            uint32_t a = (rowb + x * 2) ^ sw;
            uint16_t v = (uint16_t)((g_tmem[a & 4095] << 8) | g_tmem[(a + 1) & 4095]);
            if (t->fmt == 3) { px[0] = px[1] = px[2] = v >> 8; px[3] = v & 255; } else rgba16(v, px);
            break; }
        default: {
            uint32_t a = (t->tmem * 8 + y * t->line * 8 / 2 + x * 2) ^ sw;
            px[0] = g_tmem[a & 2047]; px[1] = g_tmem[(a + 1) & 2047];
            px[2] = g_tmem[(a & 2047) + 2048]; px[3] = g_tmem[((a + 1) & 2047) + 2048];
            break; }
        }
        memcpy(o, px, 4);
        for (int k = 0; k < 4; k++) hash = (hash ^ px[k]) * 16777619u;
    }
    return hash;
}

static void mtx_read(uint32_t a, float* m) {
    for (int i = 0; i < 16; i++) {
        int16_t ip = (int16_t)g64_r16(a + i * 2);
        uint16_t fp = g64_r16(a + 32 + i * 2);
        m[i] = (float)ip + (float)fp / 65536.0f;
    }
}
void g64_mtx_mul(const float* a, const float* b, float* o) {
    float r[16];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
        float s = 0; for (int k = 0; k < 4; k++) s += a[i * 4 + k] * b[k * 4 + j];
        r[i * 4 + j] = s;
    }
    memcpy(o, r, sizeof r);
}

#define G_LIGHTING 0x00020000u
#define G_TEXTURE_GEN 0x00040000u

static void load_vertices(uint32_t addr, int v0, int n) {
    float mvp[16]; g64_mtx_mul(S.mv, S.proj, mvp);
    for (int i = 0; i < n && v0 + i < 64; i++) {
        uint32_t a = addr + i * 16;
        float x = (int16_t)g64_r16(a), y = (int16_t)g64_r16(a + 2), z = (int16_t)g64_r16(a + 4);
        G64Vtx* o = &S.vtx[v0 + i];
        for (int j = 0; j < 3; j++) o->pos[j] = x * S.mv[j] + y * S.mv[4 + j] + z * S.mv[8 + j] + S.mv[12 + j];
        for (int j = 0; j < 4; j++) o->clip[j] = x * mvp[j] + y * mvp[4 + j] + z * mvp[8 + j] + mvp[12 + j];
        o->s = (int16_t)g64_r16(a + 8); o->t = (int16_t)g64_r16(a + 10);
        uint8_t r = g64_r8(a + 12), g = g64_r8(a + 13), b = g64_r8(a + 14), al = g64_r8(a + 15);
        if (S.geom_mode & G_LIGHTING) {
            float nx = (int8_t)r, ny = (int8_t)g, nz = (int8_t)b, w[3];
            for (int j = 0; j < 3; j++) w[j] = nx * S.mv[j] + ny * S.mv[4 + j] + nz * S.mv[8 + j];
            float l = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]); if (l < 1e-6f) l = 1;
            for (int j = 0; j < 3; j++) o->nrm[j] = w[j] / l;
            // simple lighting: ambient + one light from the lights the game loaded
            float lit[3]; for (int j = 0; j < 3; j++) lit[j] = S.amb[j];
            for (int k = 0; k < S.num_lights; k++) {
                float d = o->nrm[0] * S.ldir[k][0] + o->nrm[1] * S.ldir[k][1] + o->nrm[2] * S.ldir[k][2];
                if (d > 0) for (int j = 0; j < 3; j++) lit[j] += S.lcol[k][j] * d;
            }
            for (int j = 0; j < 3; j++) o->col[j] = lit[j] > 1 ? 1 : lit[j];
            if (S.geom_mode & G_TEXTURE_GEN) {
                o->s = (o->nrm[0] * 0.5f + 0.5f) * 32768.0f;
                o->t = (-o->nrm[1] * 0.5f + 0.5f) * 32768.0f;
            }
        } else {
            o->nrm[0] = 0; o->nrm[1] = 1; o->nrm[2] = 0;
            o->col[0] = r / 255.0f; o->col[1] = g / 255.0f; o->col[2] = b / 255.0f;
        }
        o->col[3] = al / 255.0f;
    }
}

static void tri(G64DlSink* sink, int a, int b, int c) {
    if (a >= 64 || b >= 64 || c >= 64) return;
    if (S.tex_dirty) {
        S.tex_dirty = 0;
        G64Tile* t = &g_tiles[S.tex_tile];
        int w = ((t->lrs - t->uls) >> 2) + 1, h = ((t->lrt - t->ult) >> 2) + 1;
        int cms = t->cms, cmt = t->cmt;
        if (t->masks && (1 << t->masks) < w) { w = 1 << t->masks; cms &= ~2; }
        if (t->maskt && (1 << t->maskt) < h) { h = 1 << t->maskt; cmt &= ~2; }
        S.tex.valid = S.tex_on && w > 0 && h > 0 && w <= 256 && h <= 256;
        S.tex.tile = *t; S.tex.w = w; S.tex.h = h; S.tex.cms = cms; S.tex.cmt = cmt;
        S.tex.uls = t->uls / 4.0f; S.tex.ult = t->ult / 4.0f;
        S.tex.gen++;
    }
    const G64Vtx* v[3] = { &S.vtx[a], &S.vtx[b], &S.vtx[c] };
    sink->tri(sink, &S, v);
}

void g64_dl_reset(void) {
    memset(&S, 0, sizeof S);
    memset(g_segments, 0, sizeof g_segments);
    g_tlut = 0;
    for (int i = 0; i < 16; i += 5) S.mv[i] = S.proj[i] = 1;
    for (int i = 0; i < 4; i++) S.prim[i] = S.env[i] = 1;
    S.comb_tex = 1; S.comb_tex_alpha = 1; S.tex_dirty = 1;
    for (int j = 0; j < 3; j++) S.amb[j] = 1;
}
const G64DlState* g64_dl_state(void) { return &S; }

void g64_dl_run(G64DlSink* sink, uint32_t addr, int depth) {
    if (depth > 16) return;
    for (int guard = 0; guard < 200000; guard++, addr += 8) {
        if (++S.cmds > 400000) return;
        if (sink->limit && depth == 0 && addr >= sink->limit) return;
        uint32_t hi = g64_r32(addr), lo = g64_r32(addr + 4);
        uint8_t op = hi >> 24;
        if (sink->cmd && sink->cmd(sink, &S, addr, hi, lo, depth)) continue;
        switch (op) {
        case 0x01: { // G_MTX
            uint8_t p = (hi >> 16) & 0xFF;
            float m[16]; mtx_read(g64_seg_addr(lo), m);
            if (p & 1) { if (p & 2) memcpy(S.proj, m, sizeof m); else g64_mtx_mul(m, S.proj, S.proj); break; }
            if ((p & 4) && S.mtx_sp < 10) memcpy(S.mtx_stack[S.mtx_sp++], S.mv, sizeof S.mv);
            if (p & 2) memcpy(S.mv, m, sizeof m); else g64_mtx_mul(m, S.mv, S.mv);
            S.mtx_addr = g64_seg_addr(lo);
            break; }
        case 0xBD: if (S.mtx_sp > 0) memcpy(S.mv, S.mtx_stack[--S.mtx_sp], sizeof S.mv); break;
        case 0x03: { // G_MOVEMEM: lights (F3DEX: 0x86.. light 1.., 0x94 ambient is the last light)
            uint8_t idx = (hi >> 16) & 0xFF; uint32_t a = g64_seg_addr(lo);
            if (idx >= 0x86 && idx <= 0x94) {
                int k = (idx - 0x86) / 2;
                float col[3] = { g64_r8(a) / 255.0f, g64_r8(a + 1) / 255.0f, g64_r8(a + 2) / 255.0f };
                if (k >= S.num_lights) {  // ambient (after the directional lights)
                    memcpy(S.amb, col, sizeof col);
                } else {
                    memcpy(S.lcol[k], col, sizeof col);
                    float d[3] = { (int8_t)g64_r8(a + 8), (int8_t)g64_r8(a + 9), (int8_t)g64_r8(a + 10) };
                    float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); if (l < 1e-6f) l = 1;
                    for (int j = 0; j < 3; j++) S.ldir[k][j] = d[j] / l;
                }
            }
            break; }
        case 0xBC: { // G_MOVEWORD
            uint8_t idx = hi & 0xFF; uint16_t off = (hi >> 8) & 0xFFFF;
            if (idx == 6) g_segments[(off / 4) & 15] = lo & 0x00FFFFFF;
            else if (idx == 2) S.num_lights = (int)((lo - 0x80000000u) / 32) - 1;   // G_MW_NUMLIGHT
            if (S.num_lights < 0 || S.num_lights > 7) S.num_lights = 1;
            break; }
        case 0xB2: { int w = (hi >> 16) & 0xFF, vi = (hi & 0xFFFF) / 2;
            if (vi < 64) {
                if (w == 0x14) { S.vtx[vi].s = (int16_t)(lo >> 16); S.vtx[vi].t = (int16_t)(lo & 0xFFFF); }
                else if (w == 0x10) for (int j = 0; j < 4; j++) S.vtx[vi].col[j] = ((lo >> (24 - 8 * j)) & 0xFF) / 255.0f;
            }
            break; }
        case 0x04: { int v0 = ((hi >> 16) & 0xFF) / 2, n = (hi & 0xFFFF) >> 10; load_vertices(g64_seg_addr(lo), v0, n); break; }
        case 0xBF: tri(sink, ((lo >> 16) & 0xFF) / 2, ((lo >> 8) & 0xFF) / 2, (lo & 0xFF) / 2); break;
        case 0xB1: tri(sink, ((hi >> 16) & 0xFF) / 2, ((hi >> 8) & 0xFF) / 2, (hi & 0xFF) / 2);
                   tri(sink, ((lo >> 16) & 0xFF) / 2, ((lo >> 8) & 0xFF) / 2, (lo & 0xFF) / 2); break;
        case 0xB5: { // G_QUAD (F3DEX 1: line3d slot, used as quad in some builds) - treat as two tris
            int a = ((lo >> 24) & 0xFF) / 2, b = ((lo >> 16) & 0xFF) / 2, c = ((lo >> 8) & 0xFF) / 2, d = (lo & 0xFF) / 2;
            tri(sink, a, b, c); tri(sink, a, c, d); break; }
        case 0x06: { uint32_t to = g64_seg_addr(lo);
            g64_dl_run(sink, to, depth + 1);
            if (((hi >> 16) & 0xFF) == 1) return;
            break; }
        case 0xB8: return;
        case 0xBB: S.tex_scale_s = (lo >> 16) / 65536.0f; S.tex_scale_t = (lo & 0xFFFF) / 65536.0f;
                   S.tex_tile = (hi >> 8) & 7; S.tex_on = hi & 0xFF; S.tex_dirty = 1; break;
        case 0xB7: S.geom_mode |= lo; break;
        case 0xB6: S.geom_mode &= ~lo; break;
        case 0xBA: { // G_SETOTHERMODE_H: only the TLUT mode matters for texture decoding
            uint32_t sh = (hi >> 8) & 0xFF, len = hi & 0xFF, mask = ((1u << len) - 1) << sh;
            if (mask & 0xC000u) { uint32_t nt = ((g_tlut & ~mask) | (lo & mask)) & 0xC000u; if (nt != g_tlut) { g_tlut = nt; S.tex_dirty = 1; } }
            break; }
        case 0xB9: break;   // othermode L
        case 0xFA: for (int i = 0; i < 4; i++) S.prim[i] = ((lo >> (24 - 8 * i)) & 0xFF) / 255.0f; break;
        case 0xFB: for (int i = 0; i < 4; i++) S.env[i] = ((lo >> (24 - 8 * i)) & 0xFF) / 255.0f; break;
        case 0xFC: { uint32_t a0 = (hi >> 20) & 15, c0 = (hi >> 15) & 31, b0 = (lo >> 28) & 15, d0 = (lo >> 15) & 7;
            S.comb_prim = (a0 == 3 || c0 == 3 || b0 == 3 || d0 == 3);
            S.comb_env = (a0 == 5 || c0 == 5 || b0 == 5 || d0 == 5);
            S.comb_shade = (a0 == 4 || c0 == 4 || b0 == 4 || d0 == 4);
            S.comb_tex = (a0 == 1 || a0 == 2 || b0 == 1 || b0 == 2 || c0 == 1 || c0 == 2 || c0 == 8 || c0 == 9 || d0 == 1 || d0 == 2);
            { uint32_t aa = (hi >> 12) & 7, ca = (hi >> 9) & 7, ba = (lo >> 12) & 7, da = (lo >> 9) & 7;
              // alpha = (aa - ba) * ca + da; ca == 0 is LOD fraction (constant here), so aa/ba only count when ca != 7 (zero)
              S.comb_tex_alpha = ((ca != 7) && (aa == 1 || aa == 2 || ba == 1 || ba == 2)) || ca == 1 || ca == 2 || da == 1 || da == 2; }
            break; }
        case 0xFD: g_timg_addr = g64_seg_addr(lo); g_timg_siz = (hi >> 19) & 3; g_timg_w = (hi & 0xFFF) + 1; break;
        case 0xF5: { G64Tile* t = &g_tiles[(lo >> 24) & 7];
            t->fmt = (hi >> 21) & 7; t->siz = (hi >> 19) & 3; t->line = (hi >> 9) & 0x1FF; t->tmem = hi & 0x1FF;
            t->pal = (lo >> 20) & 15; t->cmt = (lo >> 18) & 3; t->maskt = (lo >> 14) & 15; t->shiftt = (lo >> 10) & 15;
            t->cms = (lo >> 8) & 3; t->masks = (lo >> 4) & 15; t->shifts = lo & 15; S.tex_dirty = 1; break; }
        case 0xF2: { G64Tile* t = &g_tiles[(lo >> 24) & 7];
            t->uls = (hi >> 12) & 0xFFF; t->ult = hi & 0xFFF; t->lrs = (lo >> 12) & 0xFFF; t->lrt = lo & 0xFFF; S.tex_dirty = 1; break; }
        case 0xF3: load_block((lo >> 24) & 7, (lo >> 12) & 0xFFF, lo & 0xFFF); S.tex_dirty = 1; break;
        case 0xF4: load_tile((lo >> 24) & 7, (hi >> 12) & 0xFFF, hi & 0xFFF, (lo >> 12) & 0xFFF, lo & 0xFFF); S.tex_dirty = 1; break;
        case 0xF0: load_tlut((lo >> 24) & 7, (lo >> 14) & 0x3FF); S.tex_dirty = 1; break;
        default: break;
        }
    }
}
