#pragma once

// Android currently uses the software GE renderer and presents its framebuffer
// through the Android EGL/GLES window layer. The desktop GL rasterizer and its
// post-processing pipeline are intentionally not enabled here.
//
// This compatibility layer keeps the CPU-side BT3 state consumed by gpu.cpp,
// while explicitly disabling helpers that require the desktop GL render target.
// It is not a GLES renderer and does not claim to implement the omitted effects.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Game/map state is provided by the generated game runtime.
extern float psp_map_sun[4];
extern float psp_map_lgtb[4];
extern int psp_map_water;
extern float psp_map_wlevel;
extern int psp_map_wimm;

// Shared frame and environment state used by the GE-side BT3 bookkeeping.
static uint32_t toon_fno = 0;
static float toon_env(const char* name, float fallback) {
    const char* value = std::getenv(name);
    return value && *value ? static_cast<float>(std::atof(value)) : fallback;
}

static float at_sun[4] = {0, 0, 0, 0};
static float at_zk[6] = {0, 1, 0, 0, 1, 1};
static float at_cam_y = 0.0f;
static double at_dt = 1.0 / 60.0;
static float at_pan[4] = {0, 0, 0, 0};
static bool at_ok = false;
static bool at_full = true;
static float aw_q[17 * 4] = {};
static bool aw_ok = false;

static double fg_bb[8][5] = {};
static bool fg_bbok[8] = {};

static int rn_enh = 1;
static uint32_t rn_fno = 0, rn_drawn = 0;
static float rn_flash = 0.0f, rn_wind[2] = {0.0f, 0.0f};

static const int WSR_N = 24;
static float wsr_q[4 * WSR_N] = {};
static uint32_t wsr_f = 0;

static int wat_stale = 1000;
static int wat_enh = 0;
static uint32_t wat_enh_ok = 0;
static float wat_scol[4] = {0, 0, 0, 0};

static float spk_f[8] = {};
static float spk_c[8][3] = {};
static float spk_p[8][6] = {};
static float spk_a[8][4] = {};
static float spk_d[8][4] = {};
static bool spk_any = false;

struct SpkFlame {
    float ox, oy, t, v, age, life, sw;
    int slot, id;
};
static SpkFlame spk_fl[48] = {};
static int spk_fn = 0;
static float spk_gpu[48][4] = {};

// The enhanced water particle renderer is part of the desktop GL post-process
// pipeline. Keep the call site valid but do not enqueue invisible particles.
static void wse_event(const float*, float, int, float = 0.0f, float = 0.0f) {}

// The software path still advances the shared frame counter. Shader-only
// lighting, bloom, rain, water and outline passes are not run on Android yet.
static void toon_frame() { ++toon_fno; }

// Desktop-GL-only runtime toggles. Android has no desktop GL rasterizer.
static int glr_copy_part_v = 0;
static int glr_lite_var = 0;
static int atb_var = 0;
static bool glr_copy_part() { return false; }
static bool glr_lite_on() { return false; }
static bool atb_on() { return false; }

// Vertex records are also consumed by the CPU-side GE worker code. They are
// retained as data structures, but the Android build does not submit them to
// the desktop GL renderer.
struct VtxGL {
    float x, y, z, w, u, v;
    uint32_t col;
    float tl, tf;
    uint32_t tint, ext, tp;
    float wd, wc, wet, wpad;
    uint32_t nrm, lgt;
    float px, py, pz, pf;
};
struct GvX { uint32_t key, fn; };
struct GvAg { float b[4]; bool big, tn; float z0, z1; double s[5]; };

static bool gv_noinit = false;
static std::vector<VtxGL> gv_vtx;
static std::vector<GvX> gv_x;
static std::vector<uint32_t> gv_idx;
static std::vector<GvAg> gv_agv;
static float* gv_tn = nullptr;
static size_t gv_tn_cap = 0;

static void gv_tn_fit() {
    const size_t need = gv_idx.capacity() / 3 + 1;
    if (gv_tn_cap >= need) return;
    float* next = new float[need * 6];
    if (gv_tn) {
        const size_t keep = std::min(gv_tn_cap, gv_idx.size() / 3 + 1);
        std::memcpy(next, gv_tn, keep * 6 * sizeof(float));
        delete[] gv_tn;
    }
    gv_tn = next;
    gv_tn_cap = need;
}

// The map-panel copy/zoom helpers require a GL framebuffer. Returning false
// leaves the normal software-rendered frame path in control.
struct DestGL { int w = 0, h = 0; };
static DestGL* glr_current = nullptr;
static DestGL* m3_dst = nullptr;
static void glr_m3d_pin() {}
static void glr_m3d_copy(int, int, int, int, int, bool = false) {}
static uint32_t glr_m3d_px(int, int, int) { return 0; }
static bool glr_m3d_paste(int, int, int, int, int, bool = false) { return false; }
static bool glr_m3d_under(int, int, int, int) { return false; }
static bool glr_m3d_zoom(int, int, int, int, int, float, float, float, int) { return false; }


// GPU-resident vertex worker modes belong to the desktop GL submission path.
// Keep them off until an Android-native submission backend exists.
static bool gv_df_on() { return false; }
static bool gv_mt_on() { return false; }

// Native submesh grouping depends on the desktop GL resident-mesh backend.
static int nf_grp_var = 0;

// Functions of the desktop GL rasterizer that gpu.cpp still declares; the CPU path never calls them with a result it uses.
static int glr_mips() { return 0; }
static unsigned glr_target_tex(uint32_t, int, int, int, int, int*, int*, int*) { return 0; }
static unsigned glr_upload_chain(const Chain&, unsigned, int*, int*) { return 0; }

// Shared with the hooks (wrappers60.inc, benchmark.inc); the desktop GL passes fill them, here they stay at rest.
int psp_charge_dark = 0;
int psp_spark_n = 0;
float psp_spark[8][10];
std::string psp_gpu_bm(bool) { return std::string(); }
