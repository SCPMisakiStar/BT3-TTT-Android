#pragma once
#include <cstdint>

struct Ctx;

// First-stage interpreter for PSP Allegrex/MIPS32 instructions.
// It deliberately coexists with the generated-code runtime; it is not yet
// the EBOOT loader or a complete PSP system emulator.
class MipsInterpreter {
public:
    explicit MipsInterpreter(Ctx& context);
    void reset(uint32_t entry_pc);
    bool step();
    uint32_t pc() const { return pc_; }
    const char* last_error() const { return error_; }

private:
    Ctx& c_;
    uint32_t pc_ = 0;
    uint32_t branch_target_ = 0;
    bool branch_pending_ = false;
    bool branch_likely_ = false;
    bool annul_delay_slot_ = false;
    const char* error_ = nullptr;

    bool fail(const char* message, uint32_t instruction);
    bool execute(uint32_t instruction, uint32_t current_pc);
    void schedule_branch(uint32_t target, bool likely = false);
};
