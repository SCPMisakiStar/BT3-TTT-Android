#pragma once
// Fibers for Android/Linux AArch64 (no ucontext in bionic). Included by core/threads.cpp and tests/fiber_test.cpp.
#include <cstdint>
#include <cstring>
#include <sys/mman.h>
// AArch64 user-mode context switch (Android has no ucontext): callee-saved x19-x30, sp and d8-d15; x18 (platform register) is never touched.
struct FbCtx { uint64_t x[12]; uint64_t sp; uint64_t d[8]; };
struct FbFiber { FbCtx ctx; void* map; size_t size; };
extern "C" void ttt_fb_swap(FbCtx* from, FbCtx* to);
extern "C" void ttt_fb_entry();
asm(R"(
.text
.global ttt_fb_swap
.type ttt_fb_swap,%function
ttt_fb_swap:
    stp x19, x20, [x0, #0]
    stp x21, x22, [x0, #16]
    stp x23, x24, [x0, #32]
    stp x25, x26, [x0, #48]
    stp x27, x28, [x0, #64]
    stp x29, x30, [x0, #80]
    mov x9, sp
    str x9, [x0, #96]
    stp d8, d9, [x0, #104]
    stp d10, d11, [x0, #120]
    stp d12, d13, [x0, #136]
    stp d14, d15, [x0, #152]
    ldp x19, x20, [x1, #0]
    ldp x21, x22, [x1, #16]
    ldp x23, x24, [x1, #32]
    ldp x25, x26, [x1, #48]
    ldp x27, x28, [x1, #64]
    ldp x29, x30, [x1, #80]
    ldr x9, [x1, #96]
    mov sp, x9
    ldp d8, d9, [x1, #104]
    ldp d10, d11, [x1, #120]
    ldp d12, d13, [x1, #136]
    ldp d14, d15, [x1, #152]
    ret
.size ttt_fb_swap, .-ttt_fb_swap
.global ttt_fb_entry
.type ttt_fb_entry,%function
ttt_fb_entry:
    mov x0, x19
    blr x20
    brk #0
.size ttt_fb_entry, .-ttt_fb_entry
)");
static FbFiber fb_main;           // the scheduler's own context (the OS thread running fb_loop)
static FbFiber* fb_cur = nullptr; // running fiber, nullptr = scheduler
static void fb_switch_to(void* f) { FbFiber* from = fb_cur ? fb_cur : &fb_main; fb_cur = (FbFiber*)f; ttt_fb_swap(&from->ctx, &fb_cur->ctx); }
static void fb_back() { FbFiber* from = fb_cur; fb_cur = nullptr; ttt_fb_swap(&from->ctx, &fb_main.ctx); }
static void* fb_create_raw(void (*proc)(void*), void* arg) {
    const size_t size = 16u << 20, guard = 64 * 1024;
    void* m = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (m == MAP_FAILED) return nullptr;
    mprotect(m, guard, PROT_NONE);   // stack overflow faults instead of corrupting memory
    FbFiber* f = new FbFiber();
    memset(f, 0, sizeof(*f));
    f->map = m; f->size = size;
    f->ctx.x[0] = (uint64_t)arg;               // x19
    f->ctx.x[1] = (uint64_t)proc;              // x20
    f->ctx.x[11] = (uint64_t)&ttt_fb_entry;    // x30 (lr): first swap "returns" into the entry stub
    f->ctx.sp = ((uint64_t)m + size) & ~15ull;
    return f;
}
static void* fb_convert_self() { return &fb_main; }
static void fb_delete(void* p) { FbFiber* f = (FbFiber*)p; munmap(f->map, f->size); delete f; }
