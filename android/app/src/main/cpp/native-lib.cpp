#include <jni.h>
#include <atomic>
#include <mutex>
#include <thread>

bool psp_window_init(int scale);
void psp_window_paint();
void psp_window_sleep(int ms);
bool psp_window_open();
void psp_window_bm_end(const char* path);
void psp_android_shutdown();

namespace {
std::thread platform_thread;
std::mutex thread_mutex;
std::atomic<bool> stop_requested{false};

void platform_demo_loop() {
    if (!psp_window_init(1)) return;
    while (!stop_requested.load(std::memory_order_relaxed) && psp_window_open()) {
        psp_window_paint();
        psp_window_sleep(16);
    }
    psp_android_shutdown();
}
}

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeStartPlatformDemo(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lock(thread_mutex);
    if (platform_thread.joinable()) return;
    stop_requested.store(false, std::memory_order_relaxed);
    platform_thread = std::thread(platform_demo_loop);
}

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeStopPlatformDemo(JNIEnv*, jclass) {
    {
        std::lock_guard<std::mutex> lock(thread_mutex);
        stop_requested.store(true, std::memory_order_relaxed);
        psp_window_bm_end(nullptr);
    }
    if (platform_thread.joinable()) platform_thread.join();
}
