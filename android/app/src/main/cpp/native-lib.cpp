#include <jni.h>
#include <android/log.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>

bool psp_window_init(int scale);
void psp_window_paint();
void psp_window_sleep(int ms);
bool psp_window_open();
void psp_window_bm_end(const char* path);
void psp_android_shutdown();

#ifdef DRAGONLR_RUNTIME_AVAILABLE
int psp_runtime_main(int argc, char** argv);
void psp_request_stop();
void psp_request_start();
#endif

namespace {
constexpr char LOG_TAG[] = "DragonLR";
std::thread engine_thread;
std::mutex engine_mutex;
std::atomic<bool> stop_requested{false};
std::string app_files_dir;

void engine_loop() {
#ifdef DRAGONLR_RUNTIME_AVAILABLE
    if (app_files_dir.empty()) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "App files directory was not supplied");
        return;
    }

    const std::string app_root = app_files_dir + "/DragonLR";
    const std::string game_dir = app_root + "/game";
    const std::string assets_dir = app_root + "/assets";
    const bool data_ready =
            std::filesystem::is_regular_file(game_dir + "/EBOOT.OLD") &&
            std::filesystem::is_directory(assets_dir + "/Packfile");

    if (!data_ready) {
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Game data not imported; showing Android platform test");
        if (!psp_window_init(1)) return;
        while (!stop_requested.load(std::memory_order_relaxed) && psp_window_open()) {
            psp_window_paint();
            psp_window_sleep(16);
        }
        psp_android_shutdown();
        return;
    }

    const std::string run_dir = app_root + "/generated/src";
    std::error_code ec;
    std::filesystem::create_directories(run_dir, ec);
    if (ec || chdir(run_dir.c_str()) != 0) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "Cannot enter runtime directory: %s", run_dir.c_str());
        return;
    }

    setenv("TTT_ASSETS", assets_dir.c_str(), 1);
    char executable[] = "DragonLR";
    char eboot_path[] = "../../game/EBOOT.OLD";
    char window_arg[] = "--window";
    char* argv[] = {executable, eboot_path, window_arg, nullptr};
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Starting generated TTT runtime");
    psp_runtime_main(3, argv);
    psp_android_shutdown();
#else
    if (!psp_window_init(1)) return;
    while (!stop_requested.load(std::memory_order_relaxed) && psp_window_open()) {
        psp_window_paint();
        psp_window_sleep(16);
    }
    psp_android_shutdown();
#endif
}
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeRuntimeAvailable(JNIEnv*, jclass) {
#ifdef DRAGONLR_RUNTIME_AVAILABLE
    return JNI_TRUE;
#else
    return JNI_FALSE;
#endif
}

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeSetAppDataDir(JNIEnv* env, jclass, jstring path) {
    const char* utf = path ? env->GetStringUTFChars(path, nullptr) : nullptr;
    if (!utf) return;
    app_files_dir = utf;
    env->ReleaseStringUTFChars(path, utf);
}

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeStartEngine(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lock(engine_mutex);
    if (engine_thread.joinable()) return;
    stop_requested.store(false, std::memory_order_relaxed);
#ifdef DRAGONLR_RUNTIME_AVAILABLE
    psp_request_start();
#endif
    engine_thread = std::thread(engine_loop);
}

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeStopEngine(JNIEnv*, jclass) {
    {
        std::lock_guard<std::mutex> lock(engine_mutex);
        stop_requested.store(true, std::memory_order_relaxed);
#ifdef DRAGONLR_RUNTIME_AVAILABLE
        psp_request_stop();
#endif
        psp_window_bm_end(nullptr);
    }
    if (engine_thread.joinable()) engine_thread.join();
}
