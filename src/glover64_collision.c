// Host collision. Glover's game keeps every collidable body in a list whose sentinel is D_8026A058 (links at
// +0x08/+0x0C). A body has its radius at +0x30, its position at +0x34, a mesh at +0xC8 whose data (+0x0C)
// points at the triangle count (+0x14, s16), and its prepared CollisionTriangle records (0x78 bytes each)
// at +0xE0. The ground query (func_8015B524) and the sphere response (func_80157708) both walk this list.
// The library swaps the level's static bodies for one body holding the host's triangles, so Glover's own
// physics runs against the host level.
#include "glover64_internal.h"
#include "libglover64.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#define BODY_LIST 0x8026A058u
#define PLATFORM_LIST 0x802904D4u
#define OBJ_GLOVER 0x802902D8u
#define OBJ_BALL 0x8029F978u

static uint32_t body_next(uint32_t b) { return g64_r32(b + 8); }

// Debug: list the collision bodies.
GLOVER64_API void glover64_debug_bodies(void) {
    int n = 0;
    for (uint32_t b = body_next(BODY_LIST); b != BODY_LIST && b && n < 200; b = body_next(b), n++) {
        uint32_t mesh = g64_r32(b + 0xC8), data = mesh ? g64_r32(mesh + 0xC) : 0, cnt = data ? g64_r32(data + 0x14) : 0;
        int tris = cnt ? (int16_t)g64_r16(cnt) : -1;
        g64_log("body %08X type %d flags %08X radius %.1f pos %.1f %.1f %.1f tris %d trisptr %08X",
                b, (int16_t)g64_r16(b + 0x20), g64_r32(b + 0x28), g64_rf(b + 0x30), g64_rf(b + 0x34), g64_rf(b + 0x38), g64_rf(b + 0x3C),
                tris, g64_r32(b + 0xE0));
    }
    int np = 0;
    for (uint32_t a = g64_r32(PLATFORM_LIST); a != PLATFORM_LIST && a && np < 200; a = g64_r32(a), np++) {}
    g64_log("%d bodies, %d platforms; glover %.1f %.1f %.1f", n, np, g64_rf(OBJ_GLOVER + 0x34), g64_rf(OBJ_GLOVER + 0x38), g64_rf(OBJ_GLOVER + 0x3C));
}

// ---- host collision -------------------------------------------------------------------------------------
// The game asks two things of the level: the ground under a point (func_8015B524) and pushing a moving sphere
// out of the level (func_80157708). Both walk the body list and then the platform list. When the host supplies
// collision, each call first asks the host about the space around the tested point and writes the answers as a
// few large planes (a floor, a ceiling, up to two walls) into a proxy body. For the length of the call that
// body is the only one in the body list and the platform list is empty; both lists are put back afterwards.
// Each call uses the next of PROXY_SLOTS proxy bodies, so a triangle the game remembers (the one Glover
// stands on) stays valid for a while after it was made.
#define PROXY_BASE 0x80C00000u
#define PROXY_SLOTS 256
#define PROXY_SLOT_BYTES 0x800u
#define PROXY_TRIS 8
#define PROXY_HALF 400.0f      // half size of each plane
#define NO_FLOOR -10000.0f

static const Glover64Collision* g_col; static void* g_col_user;
static float g_off[3];   // host = game + g_off
static uint32_t g_slot;

void g64_collision_set_offset(const float off[3]) { memcpy(g_off, off, sizeof g_off); }
void g64_collision_get_offset(float off[3]) { memcpy(off, g_off, sizeof g_off); }
int g64_collision_active(void) { return g_col != NULL; }
// While booting into the hub the game's own level is used; the host's collision is held back until then.
static int g_suspended;
void g64_collision_suspend(int on) { g_suspended = on; }
GLOVER64_API void glover64_set_collision(const Glover64Collision* collision, void* user) { g_col = collision; g_col_user = user; }

void func_8015BA6C(uint8_t* rdram, recomp_context* ctx);
void func_8015739C(uint8_t* rdram, recomp_context* ctx);
void glover64_orig_func_8015B524(uint8_t* rdram, recomp_context* ctx);
void glover64_orig_func_80157708(uint8_t* rdram, recomp_context* ctx);

typedef struct { uint32_t tris; int n; } Proxy;

static void cross(const float* a, const float* b, float* o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }

// One triangle with corners a, b, c (counter-clockwise seen from the side the normal points to).
static void proxy_tri(Proxy* p, const recomp_context* ctx, const float* a, const float* b, const float* c, int surface) {
    if (p->n >= PROXY_TRIS) return;
    uint32_t t = p->tris + (uint32_t)p->n * 0x78;
    for (uint32_t k = 0; k < 0x78; k += 4) g64_w32(t + k, 0);
    float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] }, n[3];
    cross(e1, e2, n);
    float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l < 1e-6f) return;
    for (int j = 0; j < 3; j++) g64_wf(t + (uint32_t)j * 4, n[j] / l);
    const float* v[3] = { a, b, c };
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) g64_wf(t + 0x10 + (uint32_t)(i * 3 + j) * 4, v[i][j]);
    g64_w8(t + 0x74, (uint8_t)surface);
    recomp_context local = *ctx; local.r29 = (gpr)(int32_t)(PROXY_BASE - 0x100);
    local.r4 = (gpr)(int32_t)t;
    func_8015BA6C(g_g64.rdram, &local);   // plane distance, projection axes, edges
    p->n++;
}
// A square through o facing n, as two triangles sharing a diagonal.
static void proxy_quad(Proxy* p, const recomp_context* ctx, const float* o, const float* n, int surface) {
    float ref[3] = { 0, 1, 0 }; if (fabsf(n[1]) > 0.9f) { ref[0] = 1; ref[1] = 0; }
    float u[3], w[3]; cross(n, ref, u);
    float l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]); for (int j = 0; j < 3; j++) u[j] /= l;
    cross(n, u, w);
    static const float su[4] = { -1, 1, 1, -1 }, sw[4] = { -1, -1, 1, 1 };
    float c[4][3];
    for (int k = 0; k < 4; k++) for (int j = 0; j < 3; j++) c[k][j] = o[j] + (su[k] * u[j] + sw[k] * w[j]) * PROXY_HALF;
    float e1[3] = { c[1][0] - c[0][0], c[1][1] - c[0][1], c[1][2] - c[0][2] }, e2[3] = { c[2][0] - c[0][0], c[2][1] - c[0][1], c[2][2] - c[0][2] }, m[3];
    cross(e1, e2, m);
    if (m[0] * n[0] + m[1] * n[1] + m[2] * n[2] > 0) { proxy_tri(p, ctx, c[0], c[1], c[2], surface); proxy_tri(p, ctx, c[0], c[2], c[3], surface); }
    else { proxy_tri(p, ctx, c[0], c[2], c[1], surface); proxy_tri(p, ctx, c[0], c[3], c[2], surface); }
}

// Fills the next proxy body around game point gp for a sphere of radius r moving by vel (may be NULL).
static uint32_t proxy_build(const recomp_context* ctx, const float* gp, float r, const float* vel) {
    uint32_t base = PROXY_BASE + (g_slot++ % PROXY_SLOTS) * PROXY_SLOT_BYTES;
    uint32_t body = base, mesh = base + 0x100, data = base + 0x120, count = base + 0x140;
    Proxy p = { base + 0x180, 0 };
    float hp[3] = { gp[0] + g_off[0], gp[1] + g_off[1], gp[2] + g_off[2] };
    float nrm[3] = { 0, 1, 0 }; int surface = 0;
    // The floor is asked from a little above the point, so a sphere resting on it still finds it.
    float fh = g_col->find_floor(g_col_user, hp[0], hp[1] + r + 10.0f, hp[2], nrm, &surface);
    if (fh > NO_FLOOR + 1) {
        float o[3] = { hp[0] - g_off[0], fh - g_off[1], hp[2] - g_off[2] };
        proxy_quad(&p, ctx, o, nrm, surface);
    }
    float ch = g_col->find_ceiling ? g_col->find_ceiling(g_col_user, hp[0], hp[1], hp[2]) : 20000.0f;
    if (ch < 19999.0f) {
        float o[3] = { hp[0] - g_off[0], ch - g_off[1], hp[2] - g_off[2] }, dn[3] = { 0, -1, 0 };
        proxy_quad(&p, ctx, o, dn, 0);
    }
    if (g_col->resolve_walls && r > 0) {
        float spd = vel ? sqrtf(vel[0] * vel[0] + vel[2] * vel[2]) : 0;
        float R = r * 1.5f + spd + 2.0f;
        float c[3] = { hp[0] + (vel ? vel[0] : 0), hp[1], hp[2] + (vel ? vel[2] : 0) };
        for (int k = 0; k < 2; k++) {
            float q[3] = { c[0], c[1], c[2] }, wn[3] = { 0, 0, 0 };
            if (!g_col->resolve_walls(g_col_user, q, R, wn)) break;
            float l = sqrtf(wn[0] * wn[0] + wn[1] * wn[1] + wn[2] * wn[2]); if (l < 1e-4f) break;
            for (int j = 0; j < 3; j++) wn[j] /= l;
            // the wall plane is where the pushed-out sphere touches it
            float o[3] = { q[0] - wn[0] * R - g_off[0], q[1] - g_off[1], q[2] - wn[2] * R - g_off[2] };
            proxy_quad(&p, ctx, o, wn, 0);
            c[0] = q[0]; c[2] = q[2];
        }
    }
    g64_w16(count, (uint16_t)p.n);
    for (int i = 0; i < p.n; i++) {   // shared diagonals are not edges the sphere can catch on
        recomp_context local = *ctx; local.r29 = (gpr)(int32_t)(PROXY_BASE - 0x100);
        local.r4 = p.n; local.r5 = (gpr)(int32_t)p.tris; local.r6 = i;
        func_8015739C(g_g64.rdram, &local);
    }
    for (uint32_t k = 0; k < 0x100; k += 4) g64_w32(body + k, 0);
    g64_w32(body + 0x08, BODY_LIST); g64_w32(body + 0x0C, BODY_LIST);
    g64_w16(body + 0x20, 60);
    g64_w32(body + 0x28, 0x00010000u);
    g64_wf(body + 0x30, PROXY_HALF * 2.0f);
    for (int j = 0; j < 3; j++) g64_wf(body + 0x34 + (uint32_t)j * 4, gp[j]);
    g64_w32(body + 0xC8, mesh); g64_w32(mesh + 0x0C, data); g64_w32(data + 0x14, count);
    g64_w32(body + 0xE0, p.tris);
    return body;
}

typedef struct { uint32_t bn, bp, pn; } SavedLists;
static SavedLists lists_swap(uint32_t body) {
    SavedLists s = { g64_r32(BODY_LIST + 8), g64_r32(BODY_LIST + 12), g64_r32(PLATFORM_LIST) };
    g64_w32(BODY_LIST + 8, body); g64_w32(BODY_LIST + 12, body);
    g64_w32(PLATFORM_LIST, PLATFORM_LIST);
    return s;
}
static void lists_restore(SavedLists s) { g64_w32(BODY_LIST + 8, s.bn); g64_w32(BODY_LIST + 12, s.bp); g64_w32(PLATFORM_LIST, s.pn); }

void func_8015B524(uint8_t* rdram, recomp_context* ctx) {
    if (g_suspended || !g_col || !g_col->find_floor) { glover64_orig_func_8015B524(rdram, ctx); return; }
    uint32_t pos = (uint32_t)ctx->r4;
    float gp[3] = { g64_rf(pos), g64_rf(pos + 4), g64_rf(pos + 8) };
    SavedLists s = lists_swap(proxy_build(ctx, gp, 0, NULL));
    glover64_orig_func_8015B524(rdram, ctx);
    lists_restore(s);
}
// Power-ups asked for by the host are started from the game thread, the next time Glover's body is moved.
void func_8018C700(uint8_t* rdram, recomp_context* ctx);
void func_801B3BB8(uint8_t* rdram, recomp_context* ctx);
static int g_pu_pending, g_pu_id, g_pu_dur;
void g64_collision_queue_powerup(int powerup, int duration) { g_pu_id = powerup; g_pu_dur = duration; g_pu_pending = 1; }
static void run_pending_powerup(const recomp_context* ctx) {
    if (!g_pu_pending) return;
    g_pu_pending = 0;
    recomp_context local = *ctx; local.r29 = ctx->r29 - 0x200;
    // ids of -100 and below set the ball's form directly (func_801B3BB8); the snowball has no power-up of its own.
    if (g_pu_id <= -100) { local.r4 = (gpr)(-(g_pu_id + 100)); func_801B3BB8(g_g64.rdram, &local); return; }
    local.r4 = (gpr)g_pu_id; local.r5 = (gpr)g_pu_dur;
    func_8018C700(g_g64.rdram, &local);
}
// Damage asked for by the host goes through the game's own hurt routine (func_801743A8(mode 0, amount)), which
// plays the hurt animation and sound and honours the game's invulnerability time after a hit.
void func_801743A8(uint8_t* rdram, recomp_context* ctx);
static int g_hurt_pending;
void g64_collision_queue_hurt(int amount) { g_hurt_pending += amount; }
static void run_pending_hurt(const recomp_context* ctx) {
    if (!g_hurt_pending) return;
    const int amount = g_hurt_pending; g_hurt_pending = 0;
    if (getenv("G64_HURTLOG")) g64_log("hurt %d: invuln %d recover %d mode %d", amount, (int)g64_r32(0x802901DCu), (int16_t)g64_r16(0x8028FBF6u), (int)g64_r32(0x801EC740u));
    if (g64_r32(0x802901DCu) != 0) return;   // still invulnerable from the last hit
    recomp_context local = *ctx; local.r29 = ctx->r29 - 0x200;
    local.r4 = 0; local.r5 = (gpr)(int16_t)amount;
    func_801743A8(g_g64.rdram, &local);
}
void func_80157708(uint8_t* rdram, recomp_context* ctx) {
    if ((uint32_t)ctx->r4 == OBJ_GLOVER) { run_pending_powerup(ctx); run_pending_hurt(ctx); }
    if (g_suspended || !g_col || !g_col->find_floor) { glover64_orig_func_80157708(rdram, ctx); return; }
    uint32_t b = (uint32_t)ctx->r4;
    float gp[3] = { g64_rf(b + 0x34), g64_rf(b + 0x38), g64_rf(b + 0x3C) };
    float vel[3] = { g64_rf(b + 0x58), g64_rf(b + 0x5C), g64_rf(b + 0x60) };
    SavedLists s = lists_swap(proxy_build(ctx, gp, g64_rf(b + 0x30), vel));
    glover64_orig_func_80157708(rdram, ctx);
    lists_restore(s);
}
