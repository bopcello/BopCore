#include "../src/arm_cpu.h"
#include "../src/arm_asm.h"
#include "../src/samples.h"
#include <cassert>
#include <cstdio>

static void runToHalt(ArmCpu& cpu, int maxSteps = 10000) {
    for (int i = 0; i < maxSteps && !cpu.state.halted; ++i) {
        cpu.step();
    }
}

int main() {
    ArmCpu cpu;

    // 1. Sample 1: Factorial of 5 = 120 (0x78) in R1 and SRAM[0x40000000]
    {
        AsmResult res = ArmAssembler::assemble(SAMPLES[0].code, cpu.mem);
        assert(res.success);
        cpu.state.reset();
        cpu.state.r[15] = res.entryPoint;
        runToHalt(cpu);
        assert(cpu.state.halted);
        assert(cpu.state.r[1] == 120);
        assert(cpu.mem.read32(0x40000000) == 120);
        std::printf("Sample 1 (Factorial): PASS (R1=%u, SRAM[0x40000000]=%u)\n",
                    cpu.state.r[1], cpu.mem.read32(0x40000000));
    }

    // 2. Sample 2: Array Sum = 100 at 0x40000010
    {
        AsmResult res = ArmAssembler::assemble(SAMPLES[1].code, cpu.mem);
        assert(res.success);
        cpu.state.reset();
        cpu.state.r[15] = res.entryPoint;
        runToHalt(cpu);
        assert(cpu.state.halted);
        assert(cpu.state.r[3] == 100);
        assert(cpu.mem.read32(0x40000010) == 100);
        std::printf("Sample 2 (Array Sum): PASS (R3=%u, SRAM[0x40000010]=%u)\n",
                    cpu.state.r[3], cpu.mem.read32(0x40000010));
    }

    // 3. Sample 3: LPC2148 GPIO0 (IOPIN0 == 0x50)
    {
        AsmResult res = ArmAssembler::assemble(SAMPLES[2].code, cpu.mem);
        assert(res.success);
        cpu.state.reset();
        cpu.state.r[15] = res.entryPoint;
        runToHalt(cpu);
        assert(cpu.state.halted);
        std::fprintf(stderr, "Sample 3 debug: R0=0x%08X R1=0x%08X R2=0x%08X R3=0x%08X IOPIN0=0x%08X IODIR0=0x%08X\n",
                    cpu.state.r[0], cpu.state.r[1], cpu.state.r[2], cpu.state.r[3],
                    cpu.mem.read32(0xE0028000), cpu.mem.read32(0xE0028008));
        assert(cpu.mem.read32(0xE0028000) == 0x50);
        assert(cpu.mem.read32(0xE0028008) == 0xFF);
        std::printf("Sample 3 (LPC2148 GPIO0): PASS (IOPIN0=0x%02X, IODIR0=0x%02X)\n",
                    cpu.mem.read32(0xE0028000), cpu.mem.read32(0xE0028008));
    }

    // 4. Sample 4: Subroutine BL / PUSH / POP (6*7 + 10 = 52)
    {
        AsmResult res = ArmAssembler::assemble(SAMPLES[3].code, cpu.mem);
        assert(res.success);
        cpu.state.reset();
        cpu.state.r[15] = res.entryPoint;
        runToHalt(cpu);
        assert(cpu.state.halted);
        assert(cpu.state.r[0] == 52);
        assert(cpu.mem.read32(0x40000000) == 52);
        std::printf("Sample 4 (Subroutine/Stack): PASS (R0=%u, SP=0x%08X)\n",
                    cpu.state.r[0], cpu.state.r[13]);
    }

    std::printf("ALL TESTS PASSED!\n");
    return 0;
}

