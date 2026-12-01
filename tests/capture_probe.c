// Drives Glover into the hub (same input script as the boot tests) and writes his captured triangles as OBJ,
// with vertex colours, uvs and the texture atlas next to it (out.obj.atlas, raw RGBA 1024x1024).
// Usage: capture_probe rom frames out.obj   (env PAD as in frame_dump)
#include "libglover64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
GLOVER64_API void glover64_debug_retrace(void);
GLOVER64_API uint32_t glover64_debug_r32(uint32_t a);
GLOVER64_API void glover64_debug_pad(uint16_t buttons, int8_t x, int8_t y);
GLOVER64_API int glover64_debug_capture(Glover64GeometryBuffers* out);
GLOVER64_API void glover64_debug_bodies(void);
static void p(const char* m) { printf("%s\n", m); fflush(stdout); }
GLOVER64_API float glover64_debug_rf(uint32_t a);
// FLAT=h: from frame FLATAT on, the host level is a flat floor at height h (game coordinates).
static float flat_h;
static float flat_floor(void* u, float x, float y, float z, float n[3], int* s) { (void)u; (void)x; (void)z; n[0] = 0; n[1] = 1; n[2] = 0; *s = 0; return y >= flat_h ? flat_h : -10000.0f; }
static float flat_ceil(void* u, float x, float y, float z) { (void)u; (void)x; (void)y; (void)z; return 20000.0f; }
static int flat_walls(void* u, float pos[3], float r, float n[3]) { (void)u; (void)pos; (void)r; (void)n; return 0; }
static float flat_water(void* u, float x, float z) { (void)u; (void)x; (void)z; return -10000.0f; }
static const Glover64Collision flat_col = { flat_floor, flat_ceil, flat_walls, flat_water };
static float pos[GLOVER64_MAX_TRIANGLES * 9], nrm[GLOVER64_MAX_TRIANGLES * 9], col[GLOVER64_MAX_TRIANGLES * 9], uv[GLOVER64_MAX_TRIANGLES * 6];
static uint8_t part[GLOVER64_MAX_TRIANGLES];
int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* rom = malloc(sz); fread(rom, 1, sz, f); fclose(f);
    int n = atoi(argv[2]);
    glover64_register_debug_print_function(p);
    if (!glover64_global_init(rom, sz)) return 1;
    const char* pad = getenv("PAD");
    for (int i = 0; i < n; i++) {
        uint16_t btn = 0; int x = 0, y = 0;
        for (const char* s = pad; s && *s; ) {
            int f0, f1, bx, sx, sy;
            if (sscanf(s, "%d-%d:%x:%d:%d", &f0, &f1, &bx, &sx, &sy) == 5 && i >= f0 && i <= f1) { btn |= bx; x = sx; y = sy; }
            s = strchr(s, ','); if (s) s++;
        }
        if (getenv("FLAT") && i == (getenv("FLATAT") ? atoi(getenv("FLATAT")) : 0)) { flat_h = (float)atof(getenv("FLAT")); glover64_set_collision(&flat_col, NULL); }
        if (getenv("FLAT") && i % 30 == 0 && i >= (getenv("FLATAT") ? atoi(getenv("FLATAT")) : 0))
            printf("f %d sf %d st %08X yaw %.3f cam %.0f %.0f %.0f glover %.1f %.1f %.1f ball %.1f %.1f %.1f\n", i, (int)glover64_debug_r32(0x802004E0u), glover64_debug_r32(0x801E7530u),
                   glover64_debug_rf(0x8028F95Cu), glover64_debug_rf(0x8028F914u), glover64_debug_rf(0x8028F918u), glover64_debug_rf(0x8028F91Cu), glover64_debug_rf(0x802902D8u + 0x34), glover64_debug_rf(0x802902D8u + 0x38), glover64_debug_rf(0x802902D8u + 0x3C),
                   glover64_debug_rf(0x8029F978u + 0x34), glover64_debug_rf(0x8029F978u + 0x38), glover64_debug_rf(0x8029F978u + 0x3C));
        glover64_debug_pad(btn, (int8_t)x, (int8_t)y);
        glover64_debug_retrace();
    }
    if (getenv("BODIES")) glover64_debug_bodies();
    Glover64GeometryBuffers g = { pos, nrm, col, uv, NULL, part, 0 };
    int nt = glover64_debug_capture(&g);
    FILE* o = fopen(argv[3], "w");
    for (int v = 0; v < nt * 3; v++) fprintf(o, "v %f %f %f %f %f %f\n", pos[v * 3], pos[v * 3 + 1], pos[v * 3 + 2], col[v * 3], col[v * 3 + 1], col[v * 3 + 2]);
    for (int v = 0; v < nt * 3; v++) fprintf(o, "vt %f %f\n", uv[v * 2], 1.0f - uv[v * 2 + 1]);
    for (int t = 0; t < nt; t++) fprintf(o, "f %d/%d %d/%d %d/%d\n", t * 3 + 1, t * 3 + 1, t * 3 + 2, t * 3 + 2, t * 3 + 3, t * 3 + 3);
    fclose(o);
    char ap[600]; snprintf(ap, sizeof ap, "%s.atlas", argv[3]);
    o = fopen(ap, "wb"); fwrite(glover64_texture_atlas(NULL), 1, GLOVER64_TEXTURE_WIDTH * GLOVER64_TEXTURE_HEIGHT * 4, o); fclose(o);
    int nb = 0; for (int t = 0; t < nt; t++) nb += part[t] == 2;
    printf("tris %d ball tris %d textures %d\n", nt, nb, glover64_texture_count());
    return 0;
}
