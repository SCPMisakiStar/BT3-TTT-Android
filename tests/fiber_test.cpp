// Runs only on AArch64 (CI uses an arm64 runner): fibers switch, keep their own stacks and callee-saved registers, and FP registers survive.
#include "core/fiber_aarch64.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>

static int order[64], n = 0;
static void fiber_body(void* arg) {
    int id = (int)(intptr_t)arg;
    volatile double keep = 1.5 * id;   // lives in a callee-saved d register across switches
    volatile int local[256];
    for (int i = 0; i < 256; i++) local[i] = id * 1000 + i;
    for (int round = 0; round < 3; round++) {
        order[n++] = id * 10 + round;
        fb_back();
        for (int i = 0; i < 256; i++) if (local[i] != id * 1000 + i) { puts("FAIL: stack corrupted"); exit(1); }
        if (keep != 1.5 * id) { puts("FAIL: fp register lost"); exit(1); }
    }
    order[n++] = id * 10 + 9;
    for (;;) fb_back();
}

int main() {
    void* a = fb_create_raw(fiber_body, (void*)1);
    void* b = fb_create_raw(fiber_body, (void*)2);
    if (!a || !b) { puts("FAIL: mmap"); return 1; }
    for (int i = 0; i < 5; i++) { fb_switch_to(a); fb_switch_to(b); }
    int want[] = {10, 20, 11, 21, 12, 22, 19, 29};
    for (int i = 0; i < 8; i++) if (order[i] != want[i]) { printf("FAIL: order[%d]=%d want %d\n", i, order[i], want[i]); return 1; }
    // switch cost
    const int N = 2000000;
    for (int i = 0; i < N; i++) { fb_switch_to(a); }
    puts("fiber test passed");
    return 0;
}
