#include <jni.h>
#include <android/log.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>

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
// ---- text log: everything the runtime prints to stdout/stderr goes to the session log file (and logcat), plus fatal signals ----
int g_log_fd = -1;
timespec g_log_t0;
void log_line(const char* text, size_t n) {
    char head[48];
    timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
    double t = (now.tv_sec - g_log_t0.tv_sec) + (now.tv_nsec - g_log_t0.tv_nsec) / 1e9;
    int h = snprintf(head, sizeof(head), "[native %8.3fs] ", t);
    if (g_log_fd >= 0) { (void)!write(g_log_fd, head, h); (void)!write(g_log_fd, text, n); if (!n || text[n - 1] != '\n') (void)!write(g_log_fd, "\n", 1); }
}
void log_reader(int fd) {
    std::string buf; char tmp[2048];
    for (;;) {
        ssize_t n = read(fd, tmp, sizeof(tmp));
        if (n <= 0) break;
        buf.append(tmp, n);
        size_t p;
        while ((p = buf.find('\n')) != std::string::npos) {
            log_line(buf.data(), p + 1);
            __android_log_print(ANDROID_LOG_INFO, "DragonLR-native", "%.*s", (int)p, buf.data());
            buf.erase(0, p + 1);
        }
        if (buf.size() > 8192) { log_line(buf.data(), buf.size()); buf.clear(); }
    }
}
void on_fatal_signal(int sig, siginfo_t* info, void*) {
    char msg[160];
    int n = snprintf(msg, sizeof(msg), "FATAL SIGNAL %d (%s) fault address %p\n", sig,
                     sig == SIGSEGV ? "SIGSEGV" : sig == SIGABRT ? "SIGABRT" : sig == SIGBUS ? "SIGBUS" : sig == SIGFPE ? "SIGFPE" : sig == SIGILL ? "SIGILL" : "?",
                     info ? info->si_addr : nullptr);
    log_line(msg, n);
    signal(sig, SIG_DFL);   // let the system report the crash as usual
    raise(sig);
}
constexpr char LOG_TAG[] = "DragonLR";
void nlog(int prio, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void nlog(int prio, const char* fmt, ...) {
    char buf[1024];
    va_list ap; va_start(ap, fmt); int n = vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
    if (n < 0) return;
    __android_log_write(prio, LOG_TAG, buf);
    log_line(buf, n < (int)sizeof(buf) ? (size_t)n : sizeof(buf) - 1);
}
std::thread engine_thread;
std::mutex engine_mutex;
std::atomic<bool> stop_requested{false};
std::string app_files_dir;

void engine_loop() {
#ifdef DRAGONLR_RUNTIME_AVAILABLE
    if (app_files_dir.empty()) {
        nlog(ANDROID_LOG_ERROR, "App files directory was not supplied");
        return;
    }

    const std::string app_root = app_files_dir + "/DragonLR";
    const std::string game_dir = app_root + "/game";
    const std::string assets_dir = app_root + "/assets";
    const bool data_ready =
            std::filesystem::is_regular_file(game_dir + "/EBOOT.OLD") &&
            std::filesystem::is_directory(assets_dir + "/Packfile") &&
            !std::filesystem::exists(app_root + "/.import-in-progress");   // partial assets of an unfinished import

    if (!data_ready) {
        nlog(ANDROID_LOG_INFO, "Game data not imported; showing Android platform test");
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
        nlog(ANDROID_LOG_ERROR, "Cannot enter runtime directory: %s", run_dir.c_str());
        return;
    }

    setenv("TTT_ASSETS", assets_dir.c_str(), 1);
    char executable[] = "DragonLR";
    char eboot_path[] = "../../game/EBOOT.OLD";
    char window_arg[] = "--window";
    char* argv[] = {executable, eboot_path, window_arg, nullptr};
    nlog(ANDROID_LOG_INFO, "Starting generated TTT runtime");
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

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeStartLog(JNIEnv* env, jclass, jstring path) {
    if (g_log_fd >= 0) return;
    const char* p = env->GetStringUTFChars(path, nullptr);
    g_log_fd = open(p, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
    env->ReleaseStringUTFChars(path, p);
    if (g_log_fd < 0) return;
    clock_gettime(CLOCK_MONOTONIC, &g_log_t0);
    int fds[2];
    if (pipe(fds) == 0) {
        dup2(fds[1], STDOUT_FILENO); dup2(fds[1], STDERR_FILENO);
        close(fds[1]);
        setvbuf(stdout, nullptr, _IOLBF, 0); setvbuf(stderr, nullptr, _IONBF, 0);
        std::thread(log_reader, fds[0]).detach();
    }
    struct sigaction sa; memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_fatal_signal; sa.sa_flags = SA_SIGINFO | SA_RESETHAND;
    for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) sigaction(sig, &sa, nullptr);
    const char* hello = "native log started (stdout/stderr and fatal signals are captured)\n";
    log_line(hello, strlen(hello));
}
