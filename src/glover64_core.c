// libglover64 core: ROM, RDRAM, boot and memory helpers.
#include "glover64_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

G64Global g_g64;

void g64_log(const char* fmt, ...) {
    char buf[1024];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (g_g64.log) g_g64.log(buf); else { fputs(buf, stderr); fputc('\n', stderr); }
}

#define RD (g_g64.rdram)
uint32_t g64_r32(uint32_t a) { return *(uint32_t*)(RD + (a & 0xFFFFFC)); }
void g64_w32(uint32_t a, uint32_t v) { *(uint32_t*)(RD + (a & 0xFFFFFC)) = v; }
float g64_rf(uint32_t a) { float f; memcpy(&f, RD + (a & 0xFFFFFC), 4); return f; }
void g64_wf(uint32_t a, float f) { memcpy(RD + (a & 0xFFFFFC), &f, 4); }
uint16_t g64_r16(uint32_t a) { return *(uint16_t*)(RD + ((a ^ 2) & 0xFFFFFE)); }
void g64_w16(uint32_t a, uint16_t v) { *(uint16_t*)(RD + ((a ^ 2) & 0xFFFFFE)) = v; }
uint8_t g64_r8(uint32_t a) { return RD[(a ^ 3) & 0xFFFFFF]; }
void g64_w8(uint32_t a, uint8_t v) { RD[(a ^ 3) & 0xFFFFFF] = v; }

GLOVER64_API void glover64_register_debug_print_function(Glover64DebugPrintFunc f) { g_g64.log = f; }

static int load_rom(const uint8_t* rom, size_t size) {
    if (size < 0x100000) { g64_log("ROM too small"); return 0; }
    uint32_t magic = (uint32_t)rom[0] << 24 | rom[1] << 16 | rom[2] << 8 | rom[3];
    g_g64.rom = (uint8_t*)malloc(size); g_g64.rom_size = (uint32_t)size;
    for (size_t i = 0; i + 3 < size; i += 4) {
        uint8_t* o = g_g64.rom + i; const uint8_t* s = rom + i;
        if (magic == 0x80371240) { o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; o[3] = s[3]; }
        else if (magic == 0x37804012) { o[0] = s[1]; o[1] = s[0]; o[2] = s[3]; o[3] = s[2]; }
        else if (magic == 0x40123780) { o[0] = s[3]; o[1] = s[2]; o[2] = s[1]; o[3] = s[0]; }
        else { g64_log("not an N64 ROM"); return 0; }
    }
    // Glover (USA): internal name "Glover", game code NGVE.
    if (memcmp(g_g64.rom + 0x20, "Glover", 6) != 0 || memcmp(g_g64.rom + 0x3B, "NGVE", 4) != 0) {
        g64_log("this is not Glover (USA)"); return 0;
    }
    return 1;
}

GLOVER64_API int glover64_global_init(const uint8_t* rom, size_t rom_size) {
    if (g_g64.initialized) glover64_global_terminate();
    if (!load_rom(rom, rom_size)) return 0;
    g_g64.rdram = (uint8_t*)calloc(1, G64_RDRAM_SIZE);
    // What the boot code (IPL3) leaves: the first 1 MB after the header at the entry point, and the OS globals.
    for (uint32_t i = 0; i < 0x100000; i += 4) {
        const uint8_t* s = g_g64.rom + 0x1000 + i;
        g64_w32(0x80100000 + i, (uint32_t)s[0] << 24 | s[1] << 16 | s[2] << 8 | s[3]);
    }
    g64_w32(0x80000300, 1);            // osTvType: NTSC
    g64_w32(0x80000304, 0);            // osRomType
    g64_w32(0x80000308, 0xB0000000);   // osRomBase
    g64_w32(0x8000030C, 0);            // osResetType: cold
    g64_w32(0x80000318, 0x400000);     // osMemSize: 4 MB
    g64_os_init();
    g64_os_boot();
    g_g64.initialized = 1;
    return 1;
}

GLOVER64_API void glover64_global_terminate(void) {
    free(g_g64.rdram); free(g_g64.rom);
    Glover64DebugPrintFunc log = g_g64.log;
    memset(&g_g64, 0, sizeof g_g64);
    g_g64.log = log;
}

GLOVER64_API void glover64_debug_retrace(void) { g64_os_retrace(); }
GLOVER64_API uint32_t glover64_debug_r32(uint32_t a) { return g64_r32(a); }
GLOVER64_API float glover64_debug_rf(uint32_t a) { return g64_rf(a); }

// Debug: which recompiled function holds the native code address pc (nearest function start at or below it).
GLOVER64_API uint32_t glover64_debug_where(const void* pc) {
    uintptr_t best = 0; uint32_t vram = 0;
    for (size_t i = 0; i < glover64_func_count; i++) {
        uintptr_t f = (uintptr_t)glover64_func_table[i].func;
        if (f <= (uintptr_t)pc && f > best) { best = f; vram = glover64_func_table[i].vram; }
    }
    return vram;
}
GLOVER64_API void glover64_debug_pad(uint16_t buttons, int8_t x, int8_t y) { g_g64.pad.buttons = buttons; g_g64.pad.stick_x = x; g_g64.pad.stick_y = y; }
GLOVER64_API void glover64_debug_w8(uint32_t a, uint8_t v) { g64_w8(a, v); }
GLOVER64_API uint8_t glover64_debug_r8(uint32_t a) { return g64_r8(a); }
