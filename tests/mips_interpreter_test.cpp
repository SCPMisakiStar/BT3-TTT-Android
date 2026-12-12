#include "cpu/mips_interpreter.h"
#include "psp.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>

uint8_t* psp_mem = nullptr;
uint32_t psp_mem_mask = 0xFFFFu;

void psp_syscall(Ctx&, uint32_t) {}
void psp_vfpu(Ctx&, uint32_t, uint32_t) {}

static uint32_t i_type(unsigned op, unsigned rs, unsigned rt, int imm) {
    return (op << 26) | (rs << 21) | (rt << 16) | (static_cast<uint16_t>(imm));
}
static uint32_t r_type(unsigned rs, unsigned rt, unsigned rd, unsigned fn) {
    return (rs << 21) | (rt << 16) | (rd << 11) | fn;
}
static void put(uint32_t address, uint32_t instruction) {
    std::memcpy(psp_mem + (address & psp_mem_mask), &instruction, 4);
}

int main() {
    uint8_t memory[65536] = {};
    psp_mem = memory;
    Ctx ctx{};
    MipsInterpreter cpu(ctx);

    // Arithmetic and register-zero invariant.
    put(0x100, i_type(9, 0, 8, 5));             // addiu t0, zero, 5
    put(0x104, i_type(9, 0, 9, 7));             // addiu t1, zero, 7
    put(0x108, r_type(8, 9, 10, 0x21));         // addu t2, t0, t1
    cpu.reset(0x100);
    assert(cpu.step() && ctx.r[8] == 5 && cpu.pc() == 0x104);
    assert(cpu.step() && ctx.r[9] == 7 && cpu.pc() == 0x108);
    assert(cpu.step() && ctx.r[10] == 12 && ctx.r[0] == 0);

    // Taken branch executes exactly one delay-slot instruction.
    std::memset(memory, 0, sizeof(memory));
    ctx = {};   // registers from the previous case (r10 == 12) must not leak into this one
    put(0x200, i_type(9, 0, 8, 1));             // t0 = 1
    put(0x204, i_type(4, 8, 8, 2));             // beq t0,t0,+2 -> 0x210
    put(0x208, i_type(9, 0, 9, 9));             // delay slot: t1 = 9
    put(0x20C, i_type(9, 0, 10, 99));           // skipped
    put(0x210, i_type(9, 0, 11, 11));           // target: t3 = 11
    cpu.reset(0x200);
    assert(cpu.step());
    assert(cpu.step() && cpu.pc() == 0x208);
    assert(cpu.step() && ctx.r[9] == 9 && cpu.pc() == 0x210);
    assert(cpu.step() && ctx.r[10] == 0 && ctx.r[11] == 11);

    // COP1 scalar add.s.
    std::memset(memory, 0, sizeof(memory));
    ctx = {};
    ctx.f[1].f = 1.25f;
    ctx.f[2].f = 2.5f;
    const uint32_t add_s = (0x11u << 26) | (16u << 21) | (2u << 16) |
                           (1u << 11) | (3u << 6);
    put(0x300, add_s);
    cpu.reset(0x300);
    assert(cpu.step());
    assert(std::fabs(ctx.f[3].f - 3.75f) < 0.00001f);

    return 0;
}
