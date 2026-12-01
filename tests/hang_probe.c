#include <string.h>
// Boots Glover; a watchdog samples the main thread's instruction pointer to find where a hang spins.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include "libglover64.h"
#include <stdio.h>
#include <stdlib.h>
GLOVER64_API void glover64_debug_retrace(void);
GLOVER64_API void glover64_debug_pad(uint16_t buttons, int8_t x, int8_t y);
GLOVER64_API void glover64_debug_w8(uint32_t a, uint8_t v);
GLOVER64_API uint32_t glover64_debug_r32(uint32_t a);
GLOVER64_API uint32_t glover64_debug_where(const void* pc);
static HANDLE g_main;
static void p(const char* m) { printf("%s\n", m); fflush(stdout); }
static DWORD WINAPI watch(void* x) {
    int secs = (int)(intptr_t)x;
    Sleep(secs * 1000);
    for (int i = 0; i < 12; i++) {
        SuspendThread(g_main);
        CONTEXT c; c.ContextFlags = CONTEXT_FULL;
        GetThreadContext(g_main, &c);
        {
            static int init; HANDLE pr = GetCurrentProcess(); if (!init) { SymInitialize(pr, NULL, TRUE); init = 1; }
            char buf[sizeof(SYMBOL_INFO) + 256]; SYMBOL_INFO* si = (SYMBOL_INFO*)buf; si->SizeOfStruct = sizeof(SYMBOL_INFO); si->MaxNameLen = 255;
            DWORD64 d = 0; STACKFRAME64 f = {0}; CONTEXT cc = c;
            f.AddrPC.Offset = c.Rip; f.AddrPC.Mode = AddrModeFlat; f.AddrStack.Offset = c.Rsp; f.AddrStack.Mode = AddrModeFlat; f.AddrFrame.Offset = c.Rbp; f.AddrFrame.Mode = AddrModeFlat;
            printf("sample:");
            for (int j = 0; j < 8 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, pr, g_main, &f, &cc, NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL); j++)
                if (SymFromAddr(pr, f.AddrPC.Offset, &d, si)) printf(" %s", si->Name);
            printf("\n");
        }
        // also walk a few return addresses on the stack
        for (int k = 0; k < 64; k++) { uint64_t v = ((uint64_t*)c.Rsp)[k]; uint32_t w = glover64_debug_where((void*)v);
            if (w && v - (uint64_t)v % 1 < 0x7FF000000000ull) { /* print plausible */ }
            (void)w; }
        fflush(stdout);
        ResumeThread(g_main);
        Sleep(100);
    }
    ExitProcess(0);
}
static LONG WINAPI crash(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode < 0xC0000000u) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = e->ContextRecord;
    {
        HANDLE pr = GetCurrentProcess(); SymInitialize(pr, NULL, TRUE);
        char buf[sizeof(SYMBOL_INFO) + 256]; SYMBOL_INFO* si = (SYMBOL_INFO*)buf; si->SizeOfStruct = sizeof(SYMBOL_INFO); si->MaxNameLen = 255;
        DWORD64 d = 0; IMAGEHLP_LINE64 ln = { sizeof ln }; DWORD dd = 0;
        if (SymFromAddr(pr, c->Rip, &d, si)) printf("SYM %s+0x%llx\n", si->Name, (unsigned long long)d);
        if (SymGetLineFromAddr64(pr, c->Rip, &dd, &ln)) printf("LINE %s:%lu\n", ln.FileName, ln.LineNumber);
        STACKFRAME64 f = {0}; f.AddrPC.Offset = c->Rip; f.AddrPC.Mode = AddrModeFlat; f.AddrStack.Offset = c->Rsp; f.AddrStack.Mode = AddrModeFlat; f.AddrFrame.Offset = c->Rbp; f.AddrFrame.Mode = AddrModeFlat;
        CONTEXT cc = *c;
        for (int i = 0; i < 16 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, pr, GetCurrentThread(), &f, &cc, NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL); i++)
            if (SymFromAddr(pr, f.AddrPC.Offset, &d, si)) printf("  at %s+0x%llx\n", si->Name, (unsigned long long)d);
    }
    printf("CRASH %08lX at %p in %08X addr %p\n", e->ExceptionRecord->ExceptionCode, (void*)c->Rip, glover64_debug_where((void*)c->Rip),
        (void*)e->ExceptionRecord->ExceptionInformation[1]);
    for (int k = 0; k < 400; k++) { uint64_t v = ((uint64_t*)c->Rsp)[k]; uint32_t w = glover64_debug_where((void*)v);
        if (w && v > (uint64_t)c->Rip - 0x1000000 && v < (uint64_t)c->Rip + 0x1000000) printf("  stack %p %08X\n", (void*)v, w); }
    fflush(stdout); ExitProcess(3);
}
int main(int argc, char** argv) {
    AddVectoredExceptionHandler(1, crash);
    const char* path = argc > 1 ? argv[1] : "recomp/glover.us.z64";
    int n = argc > 2 ? atoi(argv[2]) : 300, secs = argc > 3 ? atoi(argv[3]) : 5;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(NULL, 0, watch, (void*)(intptr_t)secs, 0, NULL);
    FILE* f = fopen(path, "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* rom = malloc(sz); fread(rom, 1, sz, f); fclose(f);
    glover64_register_debug_print_function(p);
    if (!glover64_global_init(rom, sz)) return 1;
    for (int i = 0; i < n; i++) {
        const char* pad = getenv("PAD"); uint16_t btn = 0; int x = 0, y = 0;
        for (const char* s = pad; s && *s; ) {
            int f0, f1, bx, sx, sy;
            if (sscanf(s, "%d-%d:%x:%d:%d", &f0, &f1, &bx, &sx, &sy) == 5 && i >= f0 && i <= f1) { btn |= bx; x = sx; y = sy; }
            s = strchr(s, ','); if (s) s++;
        }
        glover64_debug_pad(btn, (int8_t)x, (int8_t)y);
        for (const char* s = getenv("W8"); s && *s; ) {
            int fr; unsigned a, v;
            if (sscanf(s, "%d:%x:%x", &fr, &a, &v) == 3 && fr == i) glover64_debug_w8(a, (uint8_t)v);
            s = strchr(s, ','); if (s) s++;
        }
        glover64_debug_retrace(); if (i % 30 == 0) printf("frame %d state %u\n", i, glover64_debug_r32(0x801E7530)); }
    printf("done\n");
    return 0;
}
