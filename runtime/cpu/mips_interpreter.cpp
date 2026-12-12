#include "mips_interpreter.h"
#include "psp.h"

#include <cstdint>
#include <cstring>

namespace {
static inline int32_t si(uint32_t v) { return static_cast<int32_t>(v); }
static inline uint32_t sx16(uint32_t v) { return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v))); }
static inline uint32_t rotl32(uint32_t v, unsigned n) {
    n &= 31u; return n ? (v << n) | (v >> (32u - n)) : v;
}
static inline bool is_vfpu(uint32_t op) {
    switch (op) {
        case 0x12: case 0x18: case 0x19: case 0x1B:
        case 0x32: case 0x34: case 0x35: case 0x36: case 0x37:
        case 0x3A: case 0x3C: case 0x3D: case 0x3E: case 0x3F:
            return true;
        default: return false;
    }
}
}

MipsInterpreter::MipsInterpreter(Ctx& context) : c_(context) {}

void MipsInterpreter::reset(uint32_t entry_pc) {
    pc_ = entry_pc;
    branch_target_ = 0;
    branch_pending_ = false;
    branch_likely_ = false;
    annul_delay_slot_ = false;
    error_ = nullptr;
}

void MipsInterpreter::schedule_branch(uint32_t target, bool likely) {
    branch_target_ = target;
    branch_pending_ = true;
    branch_likely_ = likely;
}

bool MipsInterpreter::fail(const char* message, uint32_t instruction) {
    (void)instruction;
    error_ = message;
    return false;
}

bool MipsInterpreter::step() {
    if (annul_delay_slot_) {
        annul_delay_slot_ = false;
        pc_ += 4;
        return true;
    }

    const uint32_t here = pc_;
    const bool is_delay_slot = branch_pending_;
    const uint32_t delayed_target = branch_target_;
    branch_pending_ = false;
    branch_likely_ = false;

    const uint32_t instruction = psp_l32(here);
    if (!execute(instruction, here)) return false;

    // Control transfers take effect only after the following instruction.
    // A control transfer inside a delay slot is architecturally unpredictable;
    // reject it rather than silently corrupting the emulated control flow.
    if (is_delay_slot) {
        if (branch_pending_) return fail("control transfer in delay slot", instruction);
        pc_ = delayed_target;
    } else {
        // The next instruction is always the delay slot when a branch was
        // scheduled; otherwise this is ordinary sequential execution.
        pc_ = here + 4;
    }
    c_.r[0] = 0;
    return true;
}

bool MipsInterpreter::execute(uint32_t w, uint32_t pc) {
    const uint32_t op = w >> 26;
    const unsigned rs = (w >> 21) & 31u, rt = (w >> 16) & 31u;
    const unsigned rd = (w >> 11) & 31u, sa = (w >> 6) & 31u;
    const unsigned fn = w & 63u;
    const uint32_t imm = w & 0xFFFFu;
    const int32_t simm = static_cast<int16_t>(imm);
    const uint32_t a = c_.r[rs], b = c_.r[rt];
    const uint32_t next = pc + 4;
    auto wr = [&](unsigned reg, uint32_t value) { if (reg) c_.r[reg] = value; };
    auto branch = [&](bool take, bool likely = false) {
        if (take) schedule_branch(next + (static_cast<uint32_t>(simm) << 2), likely);
        else if (likely) annul_delay_slot_ = true;
    };

    // Allegrex uses COP2/opcode 0x12 for both VFPU and V condition branches.
    if (op == 0x12 && rs == 8) {
        const unsigned kind = rt & 3u;
        const bool condition = ((c_.vctrl[6] >> ((w >> 18) & 7u)) & 1u) != 0;
        const bool take = (kind == 1u || kind == 3u) ? condition : !condition;
        branch(take, kind >= 2u);
        return true;
    }
    if (is_vfpu(op)) {
        psp_vfpu(c_, pc, w);
        return true;
    }

    if (op == 0) {
        switch (fn) {
            case 0x00: wr(rd, b << sa); return true;                         // sll
            case 0x02: wr(rd, (rs == 1) ? psp_rotr(b, sa) : b >> sa); return true;
            case 0x03: wr(rd, static_cast<uint32_t>(si(b) >> sa)); return true;
            case 0x04: wr(rd, b << (a & 31)); return true;
            case 0x06: wr(rd, (sa == 1) ? psp_rotr(b, a & 31) : b >> (a & 31)); return true;
            case 0x07: wr(rd, static_cast<uint32_t>(si(b) >> (a & 31))); return true;
            case 0x08: schedule_branch(a); return true;                     // jr
            case 0x09: wr(rd, pc + 8); schedule_branch(a); return true;     // jalr
            case 0x0C: psp_syscall(c_, (w >> 6) & 0xFFFFFu); return true;
            case 0x0D: return fail("MIPS BREAK", w);
            case 0x0F: return true;                                          // sync
            case 0x10: wr(rd, c_.hi); return true;
            case 0x11: c_.hi = a; return true;
            case 0x12: wr(rd, c_.lo); return true;
            case 0x13: c_.lo = a; return true;
            case 0x18: psp_mult(c_, si(a), si(b)); return true;
            case 0x19: psp_multu(c_, a, b); return true;
            case 0x1A: psp_div(c_, si(a), si(b)); return true;
            case 0x1B: psp_divu(c_, a, b); return true;
            case 0x1C: psp_madd(c_, si(a), si(b)); return true;
            case 0x1D: psp_maddu(c_, a, b); return true;
            case 0x20: case 0x21: wr(rd, a + b); return true;               // add/addu (wrap)
            case 0x22: case 0x23: wr(rd, a - b); return true;               // sub/subu
            case 0x24: wr(rd, a & b); return true;
            case 0x25: wr(rd, a | b); return true;
            case 0x26: wr(rd, a ^ b); return true;
            case 0x27: wr(rd, ~(a | b)); return true;
            case 0x2A: wr(rd, si(a) < si(b)); return true;
            case 0x2B: wr(rd, a < b); return true;
            case 0x2C: wr(rd, si(a) > si(b) ? a : b); return true;          // Allegrex max
            case 0x2D: wr(rd, si(a) < si(b) ? a : b); return true;          // Allegrex min
            case 0x2E: psp_msub(c_, si(a), si(b)); return true;
            case 0x2F: psp_msubu(c_, a, b); return true;
            case 0x0A: if (!b) wr(rd, a); return true;                      // movz
            case 0x0B: if (b) wr(rd, a); return true;                       // movn
            default: return fail("unsupported SPECIAL instruction", w);
        }
    }

    if (op == 1) {
        const bool neg = si(a) < 0;
        switch (rt) {
            case 0: branch(neg); return true;                               // bltz
            case 1: branch(!neg); return true;                              // bgez
            case 2: branch(neg, true); return true;                         // bltzl
            case 3: branch(!neg, true); return true;                        // bgezl
            case 0x10: wr(31, pc + 8); branch(neg); return true;
            case 0x11: wr(31, pc + 8); branch(!neg); return true;
            case 0x12: wr(31, pc + 8); branch(neg, true); return true;
            case 0x13: wr(31, pc + 8); branch(!neg, true); return true;
            default: return fail("unsupported REGIMM instruction", w);
        }
    }

    if (op == 2 || op == 3) {
        if (op == 3) wr(31, pc + 8);
        schedule_branch((next & 0xF0000000u) | ((w & 0x03FFFFFFu) << 2));
        return true;
    }

    switch (op) {
        case 4: branch(a == b); return true;
        case 5: branch(a != b); return true;
        case 6: if (rt == 0) { branch(si(a) <= 0); return true; } break;
        case 7: if (rt == 0) { branch(si(a) > 0); return true; } break;
        case 8: case 9: wr(rt, a + static_cast<uint32_t>(simm)); return true;
        case 0x0A: wr(rt, si(a) < simm); return true;
        case 0x0B: wr(rt, a < sx16(imm)); return true;
        case 0x0C: wr(rt, a & imm); return true;
        case 0x0D: wr(rt, a | imm); return true;
        case 0x0E: wr(rt, a ^ imm); return true;
        case 0x0F: if (rs == 0) { wr(rt, imm << 16); return true; } break;
        case 0x14: branch(a == b, true); return true;
        case 0x15: branch(a != b, true); return true;
        case 0x16: if (rt == 0) { branch(si(a) <= 0, true); return true; } break;
        case 0x17: if (rt == 0) { branch(si(a) > 0, true); return true; } break;
        case 0x1C:
            if (fn == 0x24) { wr(rt, 0); return true; }                    // MFIC
            if (fn == 0x26) return true;                                    // MTIC (stubbed control state)
            break;
        case 0x1F:
            if (fn == 0 && sa + 1 <= 32) {                                  // EXT
                const unsigned size = rd + 1;
                wr(rt, size == 32 ? (a >> sa) : ((a >> sa) & ((1u << size) - 1u)));
                return true;
            }
            if (fn == 4 && rd >= sa) {                                      // INS
                const unsigned size = rd - sa + 1;
                const uint32_t mask = size == 32 ? 0xFFFFFFFFu : ((1u << size) - 1u) << sa;
                wr(rt, (b & ~mask) | ((a << sa) & mask));
                return true;
            }
            if (fn == 0x20 && rs == 0) {
                if (sa == 0x10) wr(rd, static_cast<uint32_t>(static_cast<int8_t>(b)));
                else if (sa == 0x18) wr(rd, static_cast<uint32_t>(static_cast<int16_t>(b)));
                else if (sa == 2) wr(rd, ((b & 0x00FF00FFu) << 8) | ((b >> 8) & 0x00FF00FFu));
                else if (sa == 3) wr(rd, psp_wsbw(b));
                else if (sa == 0x14) wr(rd, psp_bitrev(b));
                else return fail("unsupported SPECIAL3 bit operation", w);
                return true;
            }
            break;
        case 0x20: wr(rt, static_cast<uint32_t>(static_cast<int8_t>(psp_l8(a + simm)))); return true;
        case 0x21: wr(rt, static_cast<uint32_t>(static_cast<int16_t>(psp_l16(a + simm)))); return true;
        case 0x22: wr(rt, psp_lwl(b, a + simm)); return true;
        case 0x23: wr(rt, psp_l32(a + simm)); return true;
        case 0x24: wr(rt, psp_l8(a + simm)); return true;
        case 0x25: wr(rt, psp_l16(a + simm)); return true;
        case 0x26: wr(rt, psp_lwr(b, a + simm)); return true;
        case 0x28: psp_s8(a + simm, b); return true;
        case 0x29: psp_s16(a + simm, b); return true;
        case 0x2A: psp_swl(a + simm, b); return true;
        case 0x2B: psp_s32(a + simm, b); return true;
        case 0x2E: psp_swr(a + simm, b); return true;
        case 0x2F: return true;                                             // CACHE: no data-cache model
        case 0x10:                                                           // COP0 minimal
            if (rs == 0) { wr(rt, 0); return true; }                        // MFC0
            if (rs == 4) return true;                                       // MTC0 ignored in first pass
            break;
        case 0x11:                                                           // COP1 transfer/control
            if (rs == 0) { wr(rt, c_.f[rd].u); return true; }
            if (rs == 2) { wr(rt, rd == 31 ? c_.fcr31 : 0); return true; }
            if (rs == 4) { c_.f[rd].u = b; return true; }
            if (rs == 6) { if (rd == 31) { c_.fcr31 = b; c_.fcc = (b & 0x00800000u) != 0; } return true; }
            break;
        case 0x31: c_.f[rt].u = psp_l32(a + simm); return true;            // LWC1
        case 0x39: psp_s32(a + simm, c_.f[rt].u); return true;             // SWC1
        default: break;
    }

    return fail("unsupported or invalid MIPS instruction", w);
}
