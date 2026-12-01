// Runs Glover's audio microcode (aspMain, recompiled by RSPRecomp) on the CPU, the way N64ModernRuntime does.
#include <cassert>
#include <cstring>
#include <cstdint>
#include "librecomp/rsp.hpp"

uint8_t dmem[0x1000];
uint16_t rspReciprocals[512];
uint16_t rspInverseSquareRoots[512];

extern RspUcodeFunc aspMain_run;

extern "C" void glover64_rsp_init(void) {
    rspReciprocals[0] = (uint16_t)~0;
    for (uint16_t index = 1; index < 512; index++) {
        uint64_t a = index + 512, b = (uint64_t(1) << 34) / a;
        rspReciprocals[index] = (uint16_t)((b + 1) >> 8);
    }
    for (uint16_t index = 0; index < 512; index++) {
        uint64_t a = (index + 512) >> ((index % 2 == 1) ? 1 : 0), b = 1 << 17;
        while (a * (b + 1) * (b + 1) < (uint64_t(1) << 44)) b++;
        rspInverseSquareRoots[index] = (uint16_t)(b >> 1);
    }
}

// task: OSTask as 16 native words
extern "C" int glover64_rsp_run_audio(uint8_t* rdram, const uint32_t* task) {
    memcpy(&dmem[0xFC0], task, 64);
    dma_rdram_to_dmem(rdram, 0x0000, task[6], 0xF80 - 1);
    RspExitReason r = aspMain_run(rdram, task[4]);
    return r == RspExitReason::Broke;
}
