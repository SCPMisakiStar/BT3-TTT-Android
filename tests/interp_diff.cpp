// Replays tests/interp_vectors.py vectors on the C++ interpreter and compares registers, FPU state and the memory window.
//   c++ -std=c++17 -I runtime tests/interp_diff.cpp runtime/cpu/mips_interpreter.cpp -o interp_diff && ./interp_diff vec.bin
#include "cpu/mips_interpreter.h"
#include "psp.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

uint8_t* psp_mem = nullptr;
uint32_t psp_mem_mask = 0xFFFFFu;
void psp_syscall(Ctx&, uint32_t) {}
void psp_vfpu(Ctx&, uint32_t, uint32_t) {}

// NaN payload/sign is not architecturally checked: the generated runtime (host sqrtf) and the Python reference differ there
static bool feq(uint32_t a, uint32_t b) { return a == b || ((a & 0x7FFFFFFFu) > 0x7F800000u && (b & 0x7FFFFFFFu) > 0x7F800000u); }
static const uint32_t WIN = 0x00080000u, WIN_N = 512, PC = 0x1000;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = fopen(argv[1], "rb");
    if (!f) { perror("open"); return 2; }
    uint32_t n;
    if (fread(&n, 4, 1, f) != 1) return 2;
    static uint8_t memory[0x100000];
    psp_mem = memory;
    int bad = 0, shown = 0;
    for (uint32_t k = 0; k < n; k++) {
        uint32_t w, r0[32], f0[32], x0[4], r1[32], f1[32], x1[4];
        uint8_t win0[WIN_N], win1[WIN_N];
        if (fread(&w, 4, 1, f) != 1 || fread(r0, 4, 32, f) != 32 || fread(f0, 4, 32, f) != 32 || fread(x0, 4, 4, f) != 4 ||
            fread(win0, 1, WIN_N, f) != WIN_N || fread(r1, 4, 32, f) != 32 || fread(f1, 4, 32, f) != 32 ||
            fread(x1, 4, 4, f) != 4 || fread(win1, 1, WIN_N, f) != WIN_N) { fprintf(stderr, "short file at %u\n", k); return 2; }
        std::memset(memory, 0, sizeof(memory));
        std::memcpy(memory + WIN, win0, WIN_N);
        std::memcpy(memory + PC, &w, 4);
        Ctx c{};
        for (int i = 0; i < 32; i++) { c.r[i] = r0[i]; c.f[i].u = f0[i]; }
        c.hi = x0[0]; c.lo = x0[1]; c.fcc = x0[2] != 0; c.fcr31 = x0[3];
        MipsInterpreter cpu(c);
        cpu.reset(PC);
        bool ok = cpu.step();
        bool same = ok;
        for (int i = 0; i < 32 && same; i++) same = c.r[i] == r1[i] && feq(c.f[i].u, f1[i]);
        same = same && c.hi == x1[0] && c.lo == x1[1] && (uint32_t)c.fcc == x1[2] && c.fcr31 == x1[3] &&
               std::memcmp(memory + WIN, win1, WIN_N) == 0;
        if (!same) {
            bad++;
            if (shown++ < 25) {
                printf("MISMATCH w=0x%08X %s", w, ok ? "" : cpu.last_error());
                for (int i = 0; i < 32; i++) if (c.r[i] != r1[i]) printf(" r%d: got %08X want %08X", i, c.r[i], r1[i]);
                for (int i = 0; i < 32; i++) if (!feq(c.f[i].u, f1[i])) printf(" f%d: got %08X want %08X", i, c.f[i].u, f1[i]);
                if (c.hi != x1[0]) printf(" hi: got %08X want %08X", c.hi, x1[0]);
                if (c.lo != x1[1]) printf(" lo: got %08X want %08X", c.lo, x1[1]);
                if ((uint32_t)c.fcc != x1[2]) printf(" fcc: got %u want %u", (unsigned)c.fcc, x1[2]);
                if (c.fcr31 != x1[3]) printf(" fcr31: got %08X want %08X", c.fcr31, x1[3]);
                if (std::memcmp(memory + WIN, win1, WIN_N)) printf(" memory differs");
                printf("\n");
            }
        }
    }
    printf("%u vectors, %d mismatches\n", n, bad);
    return bad ? 1 : 0;
}
