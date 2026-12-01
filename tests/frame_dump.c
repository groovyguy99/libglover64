// Boots Glover and runs N retraces with an optional input script, writing CPU-rasterized frames as PNG-ready PPMs.
// Usage: frame_dump rom frames outprefix
//   SHOTS=300,600     frames to dump (default: last frame) -> <outprefix>_<frame>.ppm
//   PAD=f0-f1:BTN:x:y,...  hold buttons (hex) and stick from frame f0 to f1
//   W8=frame:addr:val,...  poke a byte at a frame (debug)
#include "libglover64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
GLOVER64_API void glover64_debug_retrace(void);
GLOVER64_API uint32_t glover64_debug_r32(uint32_t a);
GLOVER64_API int glover64_debug_frame_n(uint8_t* rgba_out, int back);
GLOVER64_API void glover64_debug_pad(uint16_t buttons, int8_t x, int8_t y);
GLOVER64_API void glover64_debug_w8(uint32_t a, uint8_t v);
GLOVER64_API void glover64_debug_threads(void);
static void p(const char* m) { printf("%s\n", m); fflush(stdout); }
static uint8_t px[320 * 240 * 4];
static void shot(const char* prefix, int frame) {
    int best = 0, cmds = 0;
    for (int b = 0; b < 4; b++) { int c = glover64_debug_frame_n(px, b); if (c > cmds) { cmds = c; best = b; } }
    glover64_debug_frame_n(px, best);
    char name[512]; snprintf(name, sizeof name, "%s_%d.ppm", prefix, frame);
    FILE* o = fopen(name, "wb"); fprintf(o, "P6 320 240 255\n");
    for (int i = 0; i < 320 * 240; i++) fwrite(px + i * 4, 1, 3, o);
    fclose(o);
    printf("frame %d state %08X cmds %d -> %s\n", frame, glover64_debug_r32(0x801E7530), cmds, name);
}
int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* rom = malloc(sz); fread(rom, 1, sz, f); fclose(f);
    int n = atoi(argv[2]);
    const char* prefix = argv[3];
    glover64_register_debug_print_function(p);
    if (!glover64_global_init(rom, sz)) return 1;
    const char* shots = getenv("SHOTS"); const char* pad = getenv("PAD"); const char* w8 = getenv("W8");
    for (int i = 0; i < n; i++) {
        uint16_t btn = 0; int x = 0, y = 0;
        for (const char* s = pad; s && *s; ) {
            int f0, f1, bx, sx, sy, used = 0;
            if (sscanf(s, "%d-%d:%x:%d:%d%n", &f0, &f1, &bx, &sx, &sy, &used) == 5 && i >= f0 && i <= f1) { btn |= bx; x = sx; y = sy; }
            s = strchr(s, ','); if (s) s++;
        }
        glover64_debug_pad(btn, (int8_t)x, (int8_t)y);
        for (const char* s = w8; s && *s; ) {
            int fr; unsigned a, v;
            if (sscanf(s, "%d:%x:%x", &fr, &a, &v) == 3 && fr == i) glover64_debug_w8(a, (uint8_t)v);
            s = strchr(s, ','); if (s) s++;
        }
        glover64_debug_retrace();
        if (shots) {
            for (const char* s = shots; s && *s; ) { if (atoi(s) == i) shot(prefix, i); s = strchr(s, ','); if (s) s++; }
        }
        if (i % 120 == 0) {
            printf("frame %d state %08X", i, glover64_debug_r32(0x801E7530));
            for (const char* s = getenv("WATCHF"); s && *s; ) {
                unsigned a = (unsigned)strtoul(s, NULL, 16); uint32_t w = glover64_debug_r32(a); float fv; memcpy(&fv, &w, 4);
                printf(" %X=%.1f", a, fv); s = strchr(s, ','); if (s) s++;
            }
            for (const char* s = getenv("WATCHW"); s && *s; ) {
                unsigned a = (unsigned)strtoul(s, NULL, 16);
                printf(" %X=%08X", a, glover64_debug_r32(a)); s = strchr(s, ','); if (s) s++;
            }
            printf("\n");
        }
    }
    if (!shots) shot(prefix, n);
    if (getenv("THREADS")) glover64_debug_threads();
    return 0;
}
