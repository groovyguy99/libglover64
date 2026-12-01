#pragma once
#include "recomp.h"
#include "../include/libglover64.h"
#include <stdint.h>
#include <stddef.h>

// Glover uses the 4 MB of a stock N64 (its heap ends at 0x80400000). libglover64 gives the recompiled code a
// 16 MB RDRAM and keeps its own area (PI handle, scratch, display lists) above 0x80800000.
#define G64_RDRAM_SIZE    0x1000000u
#define G64_PIHANDLE_ADDR 0x80800000u
#define G64_ADDR_SCRATCH  0x80800200u
#define G64_ADDR_DL       0x80810000u

typedef struct { uint32_t vram; recomp_func_t* func; } Glover64FuncEntry;
extern const Glover64FuncEntry glover64_func_table[];
extern const size_t glover64_func_count;

typedef struct { uint16_t buttons; int8_t stick_x, stick_y; } G64Pad;

typedef struct {
    uint8_t* rdram;                    // recomp layout (native-endian words)
    uint8_t* rom; uint32_t rom_size;   // big-endian z64
    G64Pad pad;
    const Glover64Collision* col; void* col_user;
    Glover64DebugPrintFunc log;
    int initialized;
    uint32_t frame;                    // vertical retraces delivered
    uint64_t count;                    // fake CP0 Count (46.875 MHz)
} G64Global;
extern G64Global g_g64;

void g64_log(const char* fmt, ...);
void g64_call(uint32_t vram, recomp_context* ctx);

// OS layer (glover64_runtime.c)
void g64_os_init(void);
void g64_os_boot(void);                        // runs the game's entry on the first game thread
void g64_os_retrace(void);                     // one vertical retrace: VI event, timers, run threads until idle
void g64_os_run(void);                         // run game threads until all are blocked
int g64_mq_send(uint32_t mq, uint32_t msg);    // non-blocking send from outside the game threads
uint32_t g64_current_thread(void);             // OSThread address of the running game thread (0 = none)
void g64_spin_yield(void);                     // busy-wait patch: sleep the running thread until the next retrace

// Hooks the OS layer calls (other modules)
void g64_gfx_task(uint32_t task);              // OSTask address of a graphics task (render capture)
void g64_audio_task(uint32_t task);            // audio task: runs aspMain
void g64_ai_buffer(uint32_t addr, uint32_t len);
void g64_ai_frequency(uint32_t hz);

uint32_t g64_r32(uint32_t a); void g64_w32(uint32_t a, uint32_t v);
float g64_rf(uint32_t a); void g64_wf(uint32_t a, float f);
uint16_t g64_r16(uint32_t a); void g64_w16(uint32_t a, uint16_t v);
uint8_t g64_r8(uint32_t a); void g64_w8(uint32_t a, uint8_t v);
static inline uint32_t g64_fbits(float f) { union { float f; uint32_t u; } v; v.f = f; return v.u; }
