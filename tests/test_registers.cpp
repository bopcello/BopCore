#include "../src/engines/arm7_engine.h"
#include "../src/engines/avr8_engine.h"
#include "../src/engines/mcs51_engine.h"
#include "../src/engines/z80_engine.h"
#include "../src/engines/riscv_engine.h"
#include <cassert>
#include <cstdio>

int main() {
    // 1. ARM7TDMI-S: Banking, 5 SPSRs, IFTM bitfields, editable regs, configurable SWI
    {
        bopcore::Arm7Engine arm("lpc2148", 60);
        assert(arm.setRegister("R0", 12345));
        assert(arm.setRegister("SPSR_fiq", 0x11111111u));
        assert(arm.setRegister("SPSR_irq", 0x22222222u));
        assert(arm.setRegister("SPSR_svc", 0x33333333u));
        assert(arm.setRegister("SPSR_abt", 0x44444444u));
        assert(arm.setRegister("SPSR_und", 0x55555555u));
        assert(arm.setRegister("R13 (SP)", 0x40007F00u)); // USR SP

        // Switch to FIQ mode (0x11) via IFTM M (Mode) flag
        assert(arm.setStatusFlag("M (Mode)", 0x11u));
        assert(arm.rawCpu().state.r[13] == 0x40007C00u); // FIQ banked SP
        assert(arm.rawCpu().state.getActiveSpsr() == 0x11111111u);
        assert(arm.setRegister("R13 (SP)", 0x40007AA0u));

        // Switch back to USR (0x10) -> USR SP restored
        assert(arm.setStatusFlag("M (Mode)", 0x10u));
        assert(arm.rawCpu().state.r[13] == 0x40007F00u);

        // Set I, F, T bits (IFTM)
        assert(arm.setStatusFlag("I (IFTM)", 1));
        assert(arm.setStatusFlag("F (IFTM)", 1));
        assert(arm.setStatusFlag("T (IFTM)", 1));
        assert(arm.rawCpu().state.flagI() && arm.rawCpu().state.flagF() && arm.rawCpu().state.flagT());

        // Test configurable SWI exception entry (haltOnSwi = false)
        arm.reset();
        arm.rawCpu().state.haltOnSwi = false;
        arm.rawCpu().state.r[15] = 0x100u;
        // Encode SWI #0 = 0xEF000000 at 0x100
        arm.rawCpu().mem.flash[0x100] = 0x00;
        arm.rawCpu().mem.flash[0x101] = 0x00;
        arm.rawCpu().mem.flash[0x102] = 0x00;
        arm.rawCpu().mem.flash[0x103] = 0xEF;
        arm.step();
        assert(!arm.isHalted());
        assert(arm.getPC() == 0x00000008u);
        assert(arm.rawCpu().state.mode() == CpuState::MODE_SVC);
        assert(arm.rawCpu().state.r14_svc == 0x104u);
        assert(arm.rawCpu().state.spsr_svc == CpuState::MODE_USR);
        std::printf("ARM7TDMI-S tests: PASS\n");
    }

    // 2. AVR8: 32 GPRs + X/Y/Z + 8 SREG flags
    {
        bopcore::Avr8Engine avr("atmega328p", 16);
        assert(avr.setRegister("R26", 0x34));
        assert(avr.setRegister("R27", 0x12));
        auto regs = avr.getRegisters();
        bool foundX = false;
        for (const auto& r : regs) if (r.name == "X (R27:R26)" && r.value == 0x1234) foundX = true;
        assert(foundX);
        assert(avr.setStatusFlag("I", 1));
        assert(avr.getStatusFlags()[1].value == 1);
        std::printf("AVR8 tests: PASS\n");
    }

    // 3. MCS-51: ACC, B, P0..P3, IE, IP, TCON, TMOD, SCON, PSW bits
    {
        bopcore::Mcs51Engine mcs("i8051", 12);
        assert(mcs.setRegister("IE", 0x82));
        assert(mcs.setRegister("P3", 0x55));
        assert(mcs.setStatusFlag("CY", 1));
        assert(mcs.getStatusFlags()[1].value == 1);
        std::printf("MCS-51 tests: PASS\n");
    }

    // 4. Z80: Core regs + F bits
    {
        bopcore::Z80Engine z80("z80", 20);
        assert(z80.setRegister("A", 0xAB));
        assert(z80.setRegister("IX", 0x4567));
        assert(z80.setStatusFlag("P/V", 1));
        std::printf("Z80 tests: PASS\n");
    }

    // 5. RISC-V: 32 GPRs, x0 hardwired RO, CSRs editable
    {
        bopcore::RiscVEngine rv("esp32c3", 160);
        assert(!rv.setRegister("x0(zero)", 99)); // must reject write to x0
        assert(rv.setRegister("x10(a0)", 0xCAFEBABEu));
        assert(rv.setRegister("mtvec", 0x40000100u));
        assert(rv.setStatusFlag("MIE", 1));
        std::printf("RISC-V tests: PASS\n");
    }

    std::printf("ALL REGISTER TESTS PASSED!\n");
    return 0;
}
