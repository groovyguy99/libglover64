// F3DEX display list interpreter (see glover64_gfx.c).
#pragma once
#include "glover64_internal.h"

typedef struct { uint8_t fmt, siz, pal, cms, cmt, masks, maskt, shifts, shiftt; uint16_t line, tmem, uls, ult, lrs, lrt; } G64Tile;

typedef struct {
    float pos[3];    // eye space (modelview applied)
    float clip[4];   // clip space (modelview * projection)
    float nrm[3];
    float col[4];    // shade colour (lit when lighting is on), 0..1
    float s, t;      // raw texture coordinates (s10.5)
} G64Vtx;

typedef struct {
    int valid; G64Tile tile; int w, h, cms, cmt; float uls, ult; int gen;
} G64TexState;

typedef struct G64DlState {
    float mv[16], proj[16], mtx_stack[10][16]; int mtx_sp;
    uint32_t mtx_addr;
    G64Vtx vtx[64];
    float amb[3], ldir[7][3], lcol[7][3]; int num_lights;
    float prim[4], env[4];
    int comb_prim, comb_env, comb_shade, comb_tex, comb_tex_alpha;
    G64TexState tex; int tex_dirty, tex_tile, tex_on;
    float tex_scale_s, tex_scale_t;
    uint32_t geom_mode;
    int cmds;
} G64DlState;

typedef struct G64DlSink G64DlSink;
struct G64DlSink {
    void (*tri)(G64DlSink* sink, const G64DlState* s, const G64Vtx* v[3]);
    // optional: return nonzero to skip the interpreter's handling of this command
    int (*cmd)(G64DlSink* sink, G64DlState* s, uint32_t addr, uint32_t hi, uint32_t lo, int depth);
    uint32_t limit;  // stop the top-level list at this address (0 = none)
    void* user;
};

uint32_t g64_seg_addr(uint32_t a);
uint32_t g64_decode_tile(const G64Tile* t, int w, int h, uint8_t* out);
void g64_mtx_mul(const float* a, const float* b, float* o);
void g64_dl_reset(void);
const G64DlState* g64_dl_state(void);
void g64_dl_run(G64DlSink* sink, uint32_t addr, int depth);
