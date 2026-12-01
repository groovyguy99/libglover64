// Boots Glover and runs N retraces, printing the game state each second.
#include "libglover64.h"
#include <stdio.h>
#include <stdlib.h>
GLOVER64_API uint32_t glover64_debug_task_counts(int audio);
GLOVER64_API void glover64_debug_retrace(void);
GLOVER64_API uint32_t glover64_debug_r32(uint32_t a);
static void p(const char* m) { printf("%s\n", m); fflush(stdout); }
int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "recomp/glover.us.z64";
    int n = argc > 2 ? atoi(argv[2]) : 300;
    FILE* f = fopen(path, "rb"); if (!f) { printf("no rom\n"); return 1; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* rom = malloc(sz); fread(rom, 1, sz, f); fclose(f);
    glover64_register_debug_print_function(p);
    if (!glover64_global_init(rom, sz)) { printf("init failed\n"); return 1; }
    printf("booted\n");
    for (int i = 0; i < n; i++) {
        glover64_debug_retrace();
        if (i % 60 == 0) printf("frame %d state %u gfx %u audio %u\n", i, glover64_debug_r32(0x801E7530),
            glover64_debug_task_counts(0), glover64_debug_task_counts(1));
    }
    return 0;
}
