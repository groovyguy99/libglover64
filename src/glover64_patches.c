// Replacements for game functions that cannot run as recompiled.
//
// Save requests: the game queues a SaveOperation (func_80132940) and then spins until the save worker, which
// runs on the input thread once a frame, has emptied the queue. On hardware the retrace interrupt lets the
// worker run during the spin. Here the requesting thread sleeps a frame at a time instead.
#include "glover64_internal.h"
#include <stdlib.h>

#define SAVE_QUEUE 0x801FA9B0u

void func_80132940(uint8_t* rdram, recomp_context* ctx);   // save_queue_push(op)
void osEepromProbe_recomp(uint8_t* rdram, recomp_context* ctx);

static void save_request(uint8_t* rdram, recomp_context* ctx, uint32_t op) {
    ctx->r4 = (gpr)op;
    func_80132940(rdram, ctx);
    while (g64_r8(SAVE_QUEUE) != 0) g64_spin_yield();
}

// save_init: probe the EEPROM, then write the save signature.
void func_80132A30(uint8_t* rdram, recomp_context* ctx) {
    ctx->r4 = (gpr)(int32_t)0x801FB268u;
    osEepromProbe_recomp(rdram, ctx);
    g64_w16(0x801EA9E0u, (uint16_t)ctx->r2);
    save_request(rdram, ctx, 8);
}
void func_80132B08(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 2); }   // read high scores
void func_80132B5C(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 1); }   // write high scores
void func_80132BB0(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 5); }   // write slots
void func_80132C04(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 4); }   // read time records
void func_80132C58(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 7); }   // read signature
void func_80132CAC(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 6); }   // read slots
void func_80132D00(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 9); }   // write checksums
void func_80132D54(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 10); }  // read checksums
void func_80132DA8(uint8_t* rdram, recomp_context* ctx) { save_request(rdram, ctx, 11); }  // flush

// Gameplay timer extend: the original, plus an optional log of who keeps input locked (G64_LOCKLOG=1).
void glover64_orig_func_80173CE8(uint8_t* rdram, recomp_context* ctx);
void func_80173CE8(uint8_t* rdram, recomp_context* ctx) {
    static int on = -1;
    if (on < 0) on = getenv("G64_LOCKLOG") != NULL;
    if (on && (g_g64.frame % 30) == 0) { extern uint32_t glover64_debug_where(const void*); g64_log("lock %d from %08X", (int)(int16_t)ctx->r4, glover64_debug_where(__builtin_return_address(0))); }
    glover64_orig_func_80173CE8(rdram, ctx);
}

// Cameo update: the original, plus an optional dump of the cutscene instructions that are running (G64_LOCKLOG=1).
void glover64_orig_func_8012AE8C(uint8_t* rdram, recomp_context* ctx);
void func_8012AE8C(uint8_t* rdram, recomp_context* ctx) {
    uint32_t cameo = (uint32_t)ctx->r4;
    if (getenv("G64_LOCKLOG") && (g_g64.frame % 120) == 0) {
        int n = (int)g64_r32(cameo + 0xC);
        g64_log("cameo %08X frame %d count %d", cameo, (int)g64_r32(cameo + 8), n);
        for (int i = 0; i < n && i < 20; i++) {
            uint32_t in = g64_r32(cameo + 0x10 + i * 4);
            g64_log("  [%d] op %d elapsed %d end %d start %d done %d target %d payload %08X %08X %08X speed %08X", i,
                (int16_t)g64_r16(in), (int16_t)g64_r16(in + 2), (int16_t)g64_r16(in + 4), (int16_t)g64_r16(in + 6),
                (int16_t)g64_r16(in + 8), (int16_t)g64_r16(in + 10), g64_r32(in + 12), g64_r32(in + 16), g64_r32(in + 20), g64_r32(in + 24));
        }
    }
    glover64_orig_func_8012AE8C(rdram, ctx);
}
