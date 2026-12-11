// BT3 fighter camera (decomp ChrCam, btl_char_cam*.c) for Graphics > BT3 camera (TTT_BT3_CAM): one shadow camera per fighter, updated
// before TTT's own update 0x08919674 from TTT's state (TTT keeps BT3's flags shifted, the cut block +0x4F0, StartCut/EndCut). Output only
// to the view copy 0x0898F130, never to the combatant (movement reads +0x474): local, lockstep safe. TTT mode untouched
#include <cmath>
#include <filesystem>
int psp_input_cam(int k);
uint32_t psp_reserve(uint32_t n);

struct ChrCamS { bool live; uint32_t at; float eye[3], pos[3], rot[3], tgt[3], yaw, ystep, side, yofs, bob, rate, frac; int hit, keys, mode, why; uint32_t cam, pw[4]; float po[4]; };
static ChrCamS bc_st[8];
static int bc_on = 0, bc_preset[4] = {0, 0, 0, 0};
static float bc_m5 = 0.0f;
static uint32_t bc_scr = 0, bc_rng = 0x2545F491u;
static const float BC_PI = 3.14159265f, BC_HPI = 1.5707963f;

static void bc_read() {
    static int n = 0;
    if (n++ % 30) return;
    const char* e = getenv("TTT_BT3_CAM");
    int on = e && *e ? atoi(e) : 0;
    if (on != bc_on) { bc_on = on; printf("cam: camara BT3 %s\n", on ? "activa" : "apagada"); }
}

static uint32_t bc_entry(uint32_t slot) {
    uint32_t t = psp_l32(0x08A7DBC8u);
    if (!t) return 0;
    uint32_t base = psp_l32(t + 4);
    int cnt = (int)psp_l32(t);
    for (int i = 0; i < cnt && i < 8; i++) { uint32_t e = base + 0x1A90u * i; if (psp_l32(e + 0xC) && psp_l32(e + 0x2C) == slot) return e; }
    return 0;
}

// CMAN as BT3 (DemoCam_Update): the demo camera update 0x089AAE1C pulls the camera 10 units back along its view axis (lui 0x4120
// at 0x089AB3E8, absent in BT3) and TTT draws it with a narrower field of view; both follow BT3
static const float CM_M5 = 433.0f * 1.1666667f / 224.0f;   // BT3 View: screenDist 433, aspectY 448*4/512/3, half height 224
static bool cm_view(uint32_t cam) {
    uint32_t b = psp_l32(0x08A7E248u);
    return b && cam >= b && (cam - b) % 0x260u == 0 && (cam - b) / 0x260u < 3;
}
static bool cm_after(uint32_t pc, Ctx& c) {
    if (pc != 0x089AB3E8u) return false;
    if (patch_cman_bt3.val) c.r[6] = 0;
    return true;
}
// 0x089ABE54(cam, eye) builds the CPU projections (+0x140, +0x180) from +0x80 and +0xC0: culling, target ring and VFX follow the same view
static void cm_mats(Ctx& c, void (*orig)(Ctx&)) {
    uint32_t cam = c.r[4];
    if (!patch_cman_bt3.val || !cm_view(cam)) { orig(c); return; }
    static const uint32_t OFF[4] = {0x80, 0x94, 0xC0, 0xD4};
    float v[4];
    for (int i = 0; i < 4; i++) v[i] = lf(cam + OFF[i]);
    float k = v[1] > 1.0f ? CM_M5 * 136.0f / v[1] : 1.0f;
    if (k < 0.4f || k > 1.2f) { orig(c); return; }
    bool c0 = v[1] != 0.0f && v[3] != 0.0f && fabsf((v[2] / v[3]) / (v[0] / v[1]) - 1.0f) < 0.1f;
    for (int i = 0; i < 4; i++) ef(cam + OFF[i], v[i] * (i < 2 || c0 ? k : 1.0f));
    orig(c);
    for (int i = 0; i < 4; i++) ef(cam + OFF[i], v[i]);
    static int logs = 0;
    if (logs < 1) { logs++; printf("cman: vista BT3, escala %.3f (+80 %.1f -> %.1f)\n", k, v[1], v[1] * k); }
}


// BT3 flag n -> TTT byte index (held +0xDC8, pulse +0xF6A, previous +0x110C / +0x12AE), proven against TTT's twins of BT3's functions
static int bc_fn(int f) { return f == 5 ? 0x12 : f == 0xE ? 0x30 : f < 0xC0 ? f + 0x31 : f + 0x33; }
static bool bc_f(uint32_t cb, int f) { int n = bc_fn(f); return (psp_l8(cb + 0xDC8u + n) | psp_l8(cb + 0xF6Au + n)) != 0; }
static bool bc_pf(uint32_t cb, int f) { int n = bc_fn(f); return (psp_l8(cb + 0x110Cu + n) | psp_l8(cb + 0x12AEu + n)) != 0; }
static bool bc_ok(uint32_t p) { return p >= 0x08800000u && p < 0x10000000u; }
static void bc_v(uint32_t a, float* o) { o[0] = lf(a); o[1] = lf(a + 4); o[2] = lf(a + 8); }
static float bc_len(const float* v) { return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static float bc_lxz(const float* v) { return sqrtf(v[0] * v[0] + v[2] * v[2]); }
static float bc_cl(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float bc_ease(float u) { u = u * 2.0f - 1.0f; u = -u * fabsf(u) + u * 2.0f; return u * 0.5f + 0.5f; }
static float bc_appr(float v, float t, float s) { return v < t ? std::min(v + s, t) : std::max(v - s, t); }
static float bc_k() { return battle60() ? 0.5f : 1.0f; }   // BT3 constants are per 1/30 s frame
static float bc_rk(float r) { r = bc_cl(r, 0.0f, 1.0f); return bc_k() < 1.0f ? 1.0f - sqrtf(1.0f - r) : r; }
static void bc_rx(float* o, float a) { float c = cosf(a), s = sinf(a), y = o[1] * c - o[2] * s, z = o[1] * s + o[2] * c; o[1] = y; o[2] = z; }
static void bc_ry(float* o, float a) { float c = cosf(a), s = sinf(a), x = o[0] * c + o[2] * s, z = o[2] * c - o[0] * s; o[0] = x; o[2] = z; }

static uint32_t bc_opp(uint32_t cb) {
    int i = (int)psp_l32(cb + 0x14);
    uint32_t t = psp_l32(0x08A7DBC8u);
    return t ? psp_l32(t + 4) + 0x1A90u * (uint32_t)(i < 0 ? 0 : i) : 0;
}
static float bc_h(uint32_t cb) { uint32_t e = entity_of(cb); float h = e ? lf(e + 0x1034) : 0.0f; return h > 0.5f ? h : 20.0f; }
static void bc_tpos(uint32_t op, float* o) { bc_v(psp_l32(op + 0x3F0) & 0x40 ? op + 0x370 : op + 0x40, o); }   // BtlChar_GetSnapPos(6)
static bool bc_node(uint32_t cb, uint32_t n, float* o) {
    uint32_t e = entity_of(cb), p = e ? psp_l32(e + 0xDACu + 4u * n) : 0;
    if (!bc_ok(p)) { bc_v(cb + 0x40, o); return false; }
    bc_v(p + 0x40, o);
    return true;
}
static void bc_look(uint32_t cb, float* o) { uint32_t e = entity_of(cb), p = e ? psp_l32(e + 0xFE0) : 0; bc_v(bc_ok(p) ? p : cb + 0x40, o); }
static float bc_slim(uint32_t cb) { uint32_t e = entity_of(cb); return std::max(e ? atanf(lf(e + 0x1040)) : 0.0f, 0.785398163f); }
static bool bc_tstop() { uint32_t m = psp_l32(0x08A7DBC8u); return m && psp_l8(m + 0x3EB); }
static float bc_gf(const Ctx& c, uint32_t fn) { Ctx c2 = c; c2.r[31] = 0; psp_call(c2, fn); return c2.f[0].f; }
static float bc_oyaw(uint32_t cb, uint32_t op) {
    float p[3], o[3]; bc_v(cb + 0x40, p); bc_tpos(op, o);
    float dx = o[0] - p[0], dz = o[2] - p[2];
    return fabsf(dx) < 0.0001f && fabsf(dz) < 0.0001f ? 0.0f : atan2f(dx, dz);
}

// ChrCam_GetOffset with BT3's three presets
static float bc_ofs(float h, int m, float* o) {
    static const float P[3][3] = {{1.2f, 2.4f, -0.05f}, {1.5f, 2.8f, -0.06f}, {2.0f, 3.3f, -0.1f}};
    float d = std::max(h * 0.5f + 1.0f, 10.0f);
    o[0] = 0.0f; o[1] = -d * P[m][0]; o[2] = -d * P[m][1];
    return h * -0.001f + P[m][2];
}
static float bc_crate(float h, const float* eye, const float* t) {
    float d[3] = {t[0] - eye[0], t[1] - eye[1], t[2] - eye[2]};
    return std::min(1.0f, bc_len(d) / h * 0.2f + 0.2f);
}
static float bc_bob(ChrCamS& s, uint32_t cb) {
    if (bc_tstop() || !psp_l8(cb + 0x450 + 0x98)) { s.bob = 0.0f; return 0.0f; }
    if (bc_f(cb, 0xE)) s.bob = wrap_angle(s.bob + BC_PI / 75.0f * bc_k());
    else {
        if (s.bob > BC_HPI) s.bob = BC_PI - s.bob;
        if (s.bob < -BC_HPI) s.bob = -BC_PI - s.bob;
        s.bob = bc_appr(s.bob, 0.0f, BC_PI / 30.0f * bc_k());
    }
    return sinf(s.bob) * 1.5f;
}

// pitch blend shared by CalcFixed and CalcLockOn
static void bc_pitch(const float* dir, float mp, float& a, float& b) {
    a = bc_cl(-asinf(bc_cl(dir[1], -1.0f, 1.0f)) / mp, -1.0f, 1.0f);
    b = std::max(a, 0.0f) * 2.0f - 1.0f;
    a = -a * fabsf(a) + a * 2.0f;
    b = (-b * fabsf(b) + b * 2.0f) * 0.5f + 0.5f;
}
static void bc_place(ChrCamS& s, uint32_t cb, const float* pos, const float* O, float bp, float ry, float* eye, float* rot, float* tgt) {
    for (int i = 0; i < 3; i++) tgt[i] += pos[i];
    float sn = sinf(s.yaw), cs = cosf(s.yaw);
    eye[0] = tgt[0] - cs * O[0] + sn * O[2]; eye[1] = tgt[1] + O[1]; eye[2] = tgt[2] + sn * O[0] + cs * O[2];
    rot[0] = bp; rot[1] = ry; rot[2] = 0.0f;
    eye[1] += bc_bob(s, cb);
}

static void bc_fixed(ChrCamS& s, uint32_t cb, uint32_t op, float* eye, float* rot, float* tgt) {
    float h = bc_h(cb), pos[3], o[3], to[3], dir[3] = {0, 0, 1}, a, b;
    bc_v(cb + 0x40, pos); bc_tpos(op, o);
    for (int i = 0; i < 3; i++) to[i] = o[i] - pos[i];
    to[1] += h * 0.5f - bc_h(op) * 0.5f;
    float len = bc_len(to);
    if (len >= 0.01f) for (int i = 0; i < 3; i++) dir[i] = to[i] / len;
    const float mp = BC_PI * 0.35f;
    tgt[0] = 0.0f; tgt[1] = -h * 0.7f; tgt[2] = 0.0f;
    float O[3] = {0.0f, -h * 0.4f - 10.0f - tgt[1], -35.0f};
    bc_pitch(dir, mp, a, b);
    float pitch = a * mp * 0.4f;
    bc_rx(O, pitch);
    for (float& v : O) v *= 1.0f - b * 0.3f;
    float bp = pitch + b * 0.1f - 0.1f;
    bc_ry(O, (s.side < 0.0f ? -1.0f : 1.0f) * BC_PI * 0.4f);
    s.yofs = atan2f(-O[0], bc_lxz(to) * 0.5f - O[2]);
    bc_place(s, cb, pos, O, bp, wrap_angle(s.yaw - s.yofs), eye, rot, tgt);
}

// writes the profile byte straight into the save file that holds this profile (plain DATA.BIN, matched by the player name and the volume bytes)
static void bc_save_byte(uint32_t pf, uint32_t off) {
    const char* e = getenv("TTT_SAVE_DIR");
    std::error_code ec;
    int done = 0;
    for (auto it = std::filesystem::recursive_directory_iterator(e && *e ? e : "save", ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it->path().filename() != "DATA.BIN") continue;
        FILE* h = fopen(it->path().string().c_str(), "r+b");
        if (!h) continue;
        fseek(h, 0, SEEK_END);
        long n = ftell(h);
        std::vector<uint8_t> f(n > 0 && n < (1 << 23) ? (size_t)n : 0);
        fseek(h, 0, SEEK_SET);
        if (f.empty() || fread(f.data(), 1, f.size(), h) != f.size()) { fclose(h); continue; }
        const uint8_t* m = psp_p(pf);
        for (long o = 0; o + (long)off + 1 <= n; o += 4) {
            if (memcmp(&f[o + 0x40], m + 0x40, 0x14) || memcmp(&f[o + 0x52C0], m + 0x52C0, 6)) continue;
            fseek(h, o + (long)off, SEEK_SET);
            fputc(m[off], h);
            done++;
            break;
        }
        fclose(h);
    }
    printf("cam: distancia guardada en %d partida(s)\n", done);
}

static bool bc_split() { return lmp_hsplit && lmp_hviews >= 2; }
static void bc_lockon(ChrCamS& s, uint32_t cb, uint32_t op, float bottom, float* eye, float* rot, float* tgt) {
    float h = bc_h(cb), pos[3], o[3], to[3], dir[3] = {0, 0, 1}, O[3], a, b;
    bc_v(cb + 0x40, pos);
    pos[1] = std::min(pos[1], bottom + h * 0.5f);
    bc_tpos(op, o);
    for (int i = 0; i < 3; i++) to[i] = o[i] - pos[i];
    to[1] += h * 0.5f - bc_h(op) * 0.5f;
    float len = bc_len(to);
    if (len >= 0.01f) for (int i = 0; i < 3; i++) dir[i] = to[i] / len;
    tgt[0] = 0.0f; tgt[1] = -h * 0.7f; tgt[2] = 0.0f;
    float base = bc_ofs(h, s.mode, O);
    O[1] -= tgt[1];
    float u = bc_ease(bc_cl(len / 100.0f, 0.0f, 1.0f)) * 0.2f + 0.8f;
    for (float& v : O) v *= u;
    tgt[1] *= 1.0f - (1.0f - u) * 0.5f;
    float mp = bc_f(cb, 0xD6) ? BC_PI * 0.99f : BC_PI * 0.35f;
    bc_pitch(dir, mp, a, b);
    float pitch = mp * a * 0.4f;
    bc_rx(O, pitch);
    for (float& v : O) v *= 1.0f - b * 0.3f;
    base = base + (pitch - base * b);
    float lim = bc_slim(cb), hz = bc_lxz(to), ol = bc_lxz(O);
    float fov = atanf((bc_split() ? 256.0f : 512.0f) * 0.5f / 433.0f) * 2.0f, half = fov * 0.7f, tn = tanf(half);
    float spread = hz > 0.01f ? atanf(tn * (ol / hz)) : (tn * ol * hz > 0.0f ? BC_HPI : -BC_HPI);
    float sd = s.side / lim, turn = half + spread * (lim - fov) / lim;
    bc_ry(O, turn * sd);
    turn = (turn + spread * (lim / BC_HPI)) * 0.5f * sd;
    s.yofs = turn;
    bc_place(s, cb, pos, O, base, wrap_angle(s.yaw - turn), eye, rot, tgt);
}

static void bc_free(ChrCamS& s, uint32_t cb, float* eye, float* rot, float* tgt) {
    float h = bc_h(cb), pos[3], O[3];
    bc_v(cb + 0x40, pos);
    float pitch = bc_ofs(h, s.mode, O);
    eye[0] = pos[0] + sinf(s.yaw) * O[2]; eye[1] = pos[1] + O[1]; eye[2] = pos[2] + cosf(s.yaw) * O[2];
    tgt[0] = pos[0]; tgt[1] = pos[1] - h * 0.7f; tgt[2] = pos[2];
    rot[0] = pitch; rot[1] = s.yaw; rot[2] = 0.0f;
    eye[1] += bc_bob(s, cb);
}

// node id of the cut block: own node, CHRCUT_NODE_OPP 0x40000000 the opponent's, CHRCUT_NODE_MID 0x20000000 the midpoint of both
static void bc_cnode(uint32_t cb, uint32_t op, int32_t n, float* o) {
    uint32_t k = (uint32_t)n & 0x9FFFFFFFu;
    if (n & 0x40000000) { bc_node(op, k, o); return; }
    if (n & 0x20000000) { float p[3], q[3]; bc_node(cb, k, p); bc_node(op, k, q); for (int i = 0; i < 3; i++) o[i] = (p[i] + q[i]) * 0.5f; return; }
    bc_node(cb, k, o);
}
// ChrCam_CalcCut on the block TTT's StartCut filled (+0x4F0); read only: the timer and flags are stepped by TTT's own CalcCut
static void bc_cut(ChrCamS& s, uint32_t cb, uint32_t op, float* eye, float* rot, float* tgt, bool& snap, bool& r02) {
    const uint32_t k = cb + 0x4F0;
    int32_t timer = (int32_t)psp_l32(k + 0x98), total = (int32_t)psp_l32(k + 0x9C);
    uint32_t fl = psp_l32(k + 0xA0);
    int32_t n88 = (int32_t)psp_l32(k + 0x88), n8c = (int32_t)psp_l32(k + 0x8C), n90 = (int32_t)psp_l32(k + 0x90), n94 = (int32_t)psp_l32(k + 0x94);
    float t = total > 0 ? 1.0f - (float)timer / (float)total : 0.0f;
    float A[3], AD[3], B[3], BD[3], C[3], CD[3], tmp[3];
    bc_v(k + 0x10, A); bc_v(k + 0x20, AD); bc_v(k + 0x30, B); bc_v(k + 0x40, BD); bc_v(k + 0x50, C); bc_v(k + 0x60, CD);
    bool frozen = bc_f(cb, 0xB4), refreshed = false, usedOpp = false, usedMid = false;
    if (n88 >= 0) {
        usedOpp = n88 & 0x40000000; usedMid = !usedOpp && (n88 & 0x20000000);
        if (!(frozen && usedOpp)) bc_cnode(cb, op, n88, A);
        refreshed = true;
    }
    if (n8c >= 0) {
        if (n88 == n8c) AD[0] = AD[1] = AD[2] = 0.0f;
        else {
            bool o2 = n8c & 0x40000000;
            usedOpp |= o2; usedMid |= !o2 && (n8c & 0x20000000);
            if (!(frozen && o2)) { bc_cnode(cb, op, n8c, tmp); for (int i = 0; i < 3; i++) AD[i] = tmp[i] - A[i]; }
        }
        refreshed = true;
    }
    if (n90 >= 0 && !(frozen && (n90 & 0x40000000))) bc_cnode(cb, op, n90, C);
    if (n94 >= 0) {
        if (n90 == n94) CD[0] = CD[1] = CD[2] = 0.0f;
        else if (!(frozen && (n94 & 0x40000000))) { bc_cnode(cb, op, n94, tmp); for (int i = 0; i < 3; i++) CD[i] = tmp[i] - C[i]; }
    }
    if (refreshed) {
        if (usedOpp) bc_look(op, B);
        else if (usedMid) { float p[3], q[3]; bc_look(op, p); bc_look(cb, q); for (int i = 0; i < 3; i++) B[i] = (p[i] + q[i]) * 0.5f; }
        else bc_look(cb, B);
        BD[0] = BD[1] = BD[2] = 0.0f;
    }
    float look[3];
    for (int i = 0; i < 3; i++) { eye[i] = A[i] + AD[i] * t; tgt[i] = B[i] + BD[i] * t; look[i] = C[i] + CD[i] * t; }
    float yaw = lf(k + 0x70) + lf(k + 0x74) * t, pitch = -(lf(k + 0x78) + lf(k + 0x7C) * t), dist = lf(k + 0x80) + lf(k + 0x84) * t;
    float d[3] = {cosf(pitch) * sinf(yaw) * dist, sinf(pitch) * dist, cosf(pitch) * cosf(yaw) * dist};
    for (int i = 0; i < 3; i++) eye[i] -= d[i];
    rot[0] = rot[1] = rot[2] = 0.0f;
    for (int i = 0; i < 3; i++) d[i] = look[i] - eye[i];
    float len = bc_len(d);
    if (len > 0.001f) {
        for (float& v : d) v = bc_cl(v / len, -1.0f, 1.0f);
        rot[0] = asinf(-d[1]);
        rot[1] = fabsf(d[0]) < 0.001f && fabsf(d[2]) < 0.001f ? 0.0f : atan2f(d[0], d[2]);
    }
    bool ending = timer == 1 && !(fl & 0x80);
    snap = (fl & 0x2) || (ending && (fl & 0x4));
    r02 = (fl & 0x10) || (ending && (fl & 0x20));
    if (fl & 0x100) {
        float p[3]; bc_v(cb + 0x40, p);
        float gx = p[0] - s.eye[0], gz = p[2] - s.eye[2];
        if (fabsf(gx) > 0.001f || fabsf(gz) > 0.001f) { float lim = bc_slim(cb); s.side = bc_cl(-wrap_angle(atan2f(gx, gz) - lf(cb + 0xD4)), -lim, lim); }
    }
}

static void bc_behind(uint32_t cb, float* eye, const float* rot) {
    float nd[3], dir[3] = {sinf(rot[1]), 0.0f, cosf(rot[1])};
    bc_node(cb, 0x30, nd);
    float w = -(dir[0] * nd[0] + dir[2] * nd[2]) + bc_h(cb) * 0.15f * (cosf(rot[0]) + 1.0f) + 10.0f;
    float d = dir[0] * eye[0] + dir[2] * eye[2] + w;
    if (d > 0.0f) { eye[0] -= dir[0] * d; eye[2] -= dir[2] * d; }
}

static void bc_turn(const ChrCamS& s, uint32_t cb, uint32_t op, float* rot) {
    float o[3], p[3]; bc_tpos(op, o); bc_v(cb + 0x40, p);
    float yaw = atan2f(o[0] - s.pos[0], o[2] - s.pos[2]);
    float g[3] = {o[0] - p[0], o[1] - p[1], o[2] - p[2]}, dist = bc_len(g);
    float t = dist < 50.0f ? 1.0f : dist < 1000.0f ? 1.0f - (dist - 50.0f) / 950.0f : 0.0f;
    t = bc_ease(t) * (1.0f - s.frac);
    if (t > 0.0f) rot[1] = wrap_angle(rot[1] + wrap_angle(yaw - rot[1]) * t);
}

static int bc_trace(const Ctx& c, const float* eye, const float* tgt, float* pos, float& frac) {
    if (!bc_scr) bc_scr = psp_reserve(0x40);
    if (!bc_scr) { for (int i = 0; i < 3; i++) pos[i] = eye[i]; frac = 1.0f; return 0; }
    for (int i = 0; i < 3; i++) { ef(bc_scr + 4 * i, eye[i]); ef(bc_scr + 0x10 + 4 * i, tgt[i]); }
    ef(bc_scr + 0xC, 1.0f); ef(bc_scr + 0x1C, 1.0f);
    uint32_t hit = cl_call(c, 0x089AC748u, bc_scr + 0x20, bc_scr, bc_scr + 0x10, bc_scr + 0x30, bc_scr + 0x34, 0) & 0xFF;
    bc_v(bc_scr + 0x20, pos);
    frac = lf(bc_scr + 0x30);
    return (int)hit;
}

// ChrCam_UpdateInput: distance preset and the follow yaw (lock-on: towards the opponent, side by the camera keys or the yaw change)
static void bc_input(ChrCamS& s, const Ctx& c, uint32_t cb, uint32_t op, uint32_t slot) {
    int pk = lmp_player(psp_l32(cb + 4), psp_l32(cb + 8)), keys = pk >= 0 ? psp_input_cam(pk) : 0;
    uint32_t pf = psp_l32(0x08A7F708u);   // player 1: the game's own camera distance option (profile +0x52C6, Options writes 3..5)
    if (pk == 0 && bc_ok(pf)) { int v = psp_l8(pf + 0x52C6); bc_preset[0] = std::min(v >= 3 ? v - 3 : v, 2); }
    if (pk >= 0 && (keys & 4) && !(s.keys & 4)) {
        bc_preset[pk] = (bc_preset[pk] + 1) % 3;
        if (pk == 0 && bc_ok(pf)) { psp_s8(pf + 0x52C6, 3u + (uint32_t)bc_preset[0]); bc_save_byte(pf, 0x52C6); }
        printf("cam: distancia %d%s\n", bc_preset[pk] + 1, pk == 0 ? " (ajuste del juego)" : "");
    }
    s.mode = pk >= 0 ? bc_preset[pk] : 0;
    s.keys = keys;
    if (bc_f(cb, 5)) {
        float step = wrap_angle(bc_oyaw(cb, op) - s.yaw);
        if (!bc_f(cb, 0xCD)) step *= bc_rk(0.25f);
        s.yaw = wrap_angle(s.yaw + step);
        s.ystep = step;
        if (bc_f(cb, 0xD2)) return;
        float lim = bc_slim(cb);
        if ((bc_f(cb, 5) && !bc_pf(cb, 5)) || (!(keys & 3) && bc_f(cb, 0xD5))) s.side = s.side > 0.0f ? lim : -lim;
        else if (keys & 1) s.side = -lim;
        else if (keys & 2) s.side = lim;
        else {
            float d = s.ystep;
            if (d > BC_HPI) d -= BC_PI;
            if (d < -BC_HPI) d += BC_PI;
            s.side = bc_cl(s.side + d, -lim, lim);
        }
    } else if (bc_f(cb, 0xC9)) {
        s.yaw = wrap_angle(s.yaw + lf(cb + 0x790) * 0.0333333333f * bc_k());
        if (hud_guest(c, 0x08932010u, cb, 0x6A, 1)) s.yaw -= BC_PI / 60.0f * bc_k();
        if (hud_guest(c, 0x08932010u, cb, 0x6B, 1)) s.yaw += BC_PI / 60.0f * bc_k();
    } else if (bc_f(cb, 0xCA)) {
        float d = wrap_angle(lf(cb + 0xD4) - s.yaw);
        s.yaw = wrap_angle(bc_appr(s.yaw, s.yaw + d, std::min(sinf(fabsf(d)) * 0.05f, 0.0333333333f) * bc_k()));
    }
}

static void bc_init(ChrCamS& s, uint32_t cb) {
    const uint32_t m = cb + 0x450;
    bc_v(m, s.eye); bc_v(m + 0x10, s.pos); bc_v(m + 0x20, s.rot); bc_v(m + 0x30, s.tgt);
    s.yaw = lf(m + 0x80); s.ystep = 0.0f; s.side = lf(m + 0x88); s.yofs = 0.0f; s.bob = 0.0f; s.frac = 1.0f; s.hit = 0;
    s.rate = bc_crate(bc_h(cb), s.eye, s.tgt);
    s.why = -1;
    s.live = true;
}

// ChrCam_Update, once per battle tick per fighter, before TTT's 0x08919674 sees the same flags
static void bc_frame(const Ctx& c, uint32_t cb) {
    uint32_t slot = psp_l32(cb + 0x2C);
    if (slot >= 8 || !entity_of(cb)) return;
    ChrCamS& s = bc_st[slot];
    uint32_t now = psp_l32(0x08A78E14u);
    bool fresh = !s.live || now - s.at > 3u;
    if (fresh) bc_init(s, cb);
    s.at = now;
    uint32_t op = bc_opp(cb);
    if (!op) return;
    bc_input(s, c, cb, op, slot);
    float eye[3], rot[3], tgt[3], h = bc_h(cb);
    int why;
    bool keep = false, turn = false, snapc = false, r02 = false;
    const uint32_t k = cb + 0x4F0;
    if (bc_f(cb, 0xCC)) { for (int i = 0; i < 3; i++) { eye[i] = s.pos[i]; rot[i] = s.rot[i]; tgt[i] = s.tgt[i]; } why = 0; }
    else if ((int32_t)psp_l32(k + 0x98) > 0 || (psp_l32(k + 0xA0) & 0x80) || bc_f(cb, 0xDB)) { bc_cut(s, cb, op, eye, rot, tgt, snapc, r02); why = 1; }
    else if (bc_f(cb, 0xDC) || bc_f(cb, 0xB8)) { bc_fixed(s, cb, op, eye, rot, tgt); turn = true; why = 2; }
    else if (bc_f(cb, 5)) { bc_lockon(s, cb, op, bc_gf(c, 0x089B7524u), eye, rot, tgt); keep = turn = true; why = 3; }
    else { bc_free(s, cb, eye, rot, tgt); keep = true; why = 4; }
    float sp[3] = {0, 0, 0}, sr[2] = {0, 0}, st = 0.0f, ss = 0.0f;   // CamShake_Calc on TTT's slots, own generator (the game's rand stays untouched)
    for (int i = 0; i < 4; i++) { float v = lf(cb + 0x4B0 + 4 * i); if (ss < v) { ss = v; st = lf(cb + 0x4A0 + 4 * i); } }
    if (ss > 0.0f) {
        float amp = std::min(st * 0.05f * ss, 0.1f);
        auto rn = [&]() { bc_rng = bc_rng * 1103515245u + 12345u; return (float)((int)((bc_rng >> 16) & 0xFF) - 0x7F); };
        sr[0] = rn() * 0.0078125f * amp; sr[1] = rn() * 0.0078125f * amp;
        for (float& v : sp) v = rn() * 0.5f * amp;
    }
    for (int i = 0; i < 3; i++) eye[i] += sp[i];
    float lim = bc_gf(c, 0x089B7440u), l = bc_lxz(eye);
    if (lim < l) { eye[0] *= lim / l; eye[2] *= lim / l; }
    l = bc_lxz(tgt);
    if (lim < l) { tgt[0] *= lim / l; tgt[2] *= lim / l; }
    bool smooth = !fresh && !bc_f(cb, 0xCD) && !snapc && !bc_pf(cb, 0xCE);
    s.rate = bc_appr(s.rate, bc_crate(h, eye, tgt), 0.4f / 30.0f * bc_k());
    if (bc_f(cb, 0xCF)) s.rate = 0.3f;
    else if (bc_f(cb, 0xD0)) s.rate = 0.25f;
    else if (bc_f(cb, 0xD1) || r02) s.rate = 0.2f;
    else if (bc_tstop()) s.rate = 1.0f;
    float r = bc_rk(s.rate);
    if (smooth) for (int i = 0; i < 3; i++) s.eye[i] = eye[i] * r + s.eye[i] * (1.0f - r);
    else { for (int i = 0; i < 3; i++) s.eye[i] = eye[i]; s.rate = bc_crate(h, eye, tgt); }
    for (int i = 0; i < 3; i++) s.tgt[i] = tgt[i];
    if (keep) bc_behind(cb, s.eye, rot);
    s.hit = bc_trace(c, s.eye, s.tgt, s.pos, s.frac);
    if (s.hit && turn) bc_turn(s, cb, op, rot);
    for (int i = 0; i < 3; i++) s.rot[i] = smooth ? wrap_angle(s.rot[i] + wrap_angle(rot[i] - s.rot[i]) * r) : rot[i];
    s.rot[0] = wrap_angle(s.rot[0] + sr[0]); s.rot[1] = wrap_angle(s.rot[1] + sr[1]);
    static int logs = 0;
    if ((fresh || why != s.why) && logs < 80) {
        logs++;
        static const char* W[5] = {"mantener", "corte", "fija", "fijada", "libre"};
        float p[3]; bc_v(cb + 0x40, p);
        uint32_t e = entity_of(cb);
        printf("cam: BT3 luchador %u %s%s (accion 0x%X, corte %d/%d banderas 0x%X tabla %d/%d) altura %.1f lado %.2f yaw %.2f pos (%.0f %.0f %.0f) +950 (%.0f %.0f %.0f)\n",
               slot, W[why], fresh ? ", iniciada" : "", psp_l32(cb + 0x984), (int)psp_l32(k + 0x98), (int)psp_l32(k + 0x9C), psp_l32(k + 0xA0),
               (int)psp_l32(k), (int)psp_l32(k + 4), h, s.side, s.yaw, p[0], p[1], p[2], lf(e + 0x950), lf(e + 0x954), lf(e + 0x958));
    }
    s.why = why;
}

static bool bc_net() { uint32_t m = psp_l32(0x08B48A28u); return m >= 11 && m <= 13; }

// TTT camera: the same keys, side at +0x4D8 while locked on and the distance (+0x4CC, Options' three values 3..5); its pose feeds movement (+0x474),
// so in network battles both stay as the game set them
static void bc_ttt(uint32_t cb) {
    uint32_t slot = psp_l32(cb + 0x2C);
    if (slot >= 8 || !entity_of(cb)) return;
    int pk = lmp_player(psp_l32(cb + 4), psp_l32(cb + 8));
    if (pk < 0) return;
    ChrCamS& s = bc_st[slot];
    int keys = psp_input_cam(pk), prev = s.keys;
    s.keys = keys;
    if (bc_net()) return;
    if ((keys & 4) && !(prev & 4)) {
        // 0..2 are the near variants of 3..5 (0x0891986C swaps them by the table 0x08A6C3EC): the preset moves, the variant stays
        uint32_t m = psp_l32(cb + 0x4CC), pf = psp_l32(0x08A7F708u), p = m > 5 ? 0 : (m % 3 + 1) % 3;
        psp_s32(cb + 0x4CC, (m < 3 ? 0 : 3) + p);
        if (psp_l32(cb + 4) < 2) psp_s32(0x08B48A54u + 4u * psp_l32(cb + 4), 3 + p);   // BattleSide option A, read at each fighter reset
        if (pk == 0 && bc_ok(pf)) { psp_s8(pf + 0x52C6, 3 + p); bc_save_byte(pf, 0x52C6); }
        printf("cam: distancia TTT %u (valor %u -> %u)%s\n", p + 1, m, (m < 3 ? 0 : 3) + p, pk == 0 ? " (ajuste del juego)" : "");
    }
    if ((keys & 3) && bc_f(cb, 5)) { float lim = bc_slim(cb); ef(cb + 0x4D8, keys & 1 ? -lim : lim); }
}

static void bc_update(Ctx& c, void (*orig)(Ctx&)) {
    bc_read();
    if (!bc_on) bc_ttt(c.r[4]);
    if (bc_on) {
        auto t0 = std::chrono::steady_clock::now();
        bc_frame(c, c.r[4]);
        static double acc = 0.0;
        static int n = 0;
        acc += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        if (++n == 3600) { printf("cam: BT3 coste medio %.1f us por luchador y tick\n", acc / n); acc = 0.0; n = 0; }
    }
    orig(c);
}

static void bc_proj(Ctx& c, void (*orig)(Ctx&)) {
    uint32_t m = c.r[5];
    if (c.r[4] != 0 || !m) { orig(c); return; }
    float m0 = lf(m), m5 = lf(m + 20), m11 = lf(m + 44);
    if (!(m11 < -0.5f && m5 > 0.5f && m5 < 8.0f)) { orig(c); return; }
    uint32_t cur = psp_l32(0x08A7E25Cu);
    bool ours = false;
    for (auto& s : bc_st) if (s.live && s.cam == cur) ours = true;
    if (fabsf(m5 - CM_M5) < 0.02f) { orig(c); return; }
    bc_m5 = m5;
    float tgt = (ours && bc_on) || (patch_cman_bt3.val && cm_view(cur)) ? CM_M5 : 0.0f;
    if (tgt == 0.0f) { orig(c); return; }
    float k = tgt / m5;
    ef(m, m0 * k); ef(m + 20, m5 * k);
    orig(c);
    ef(m, m0); ef(m + 20, m5);
    static int logs = 0;
    if (logs < 4) { logs++; printf("cam: campo de vision BT3 %s(m5 %.3f -> %.3f)\n", ours ? "" : "en cman ", m5, m5 * k); }
}

static void bc_mats(ChrCamS& s, float f) {
    static const uint32_t OFF[4] = {0x80, 0x94, 0xC0, 0xD4};
    for (int i = 0; i < 4; i++) {
        uint32_t a = s.cam + OFF[i], u = psp_l32(a);
        if (u != s.pw[i]) { FReg r; r.u = u; s.po[i] = r.f; }
    }
    bool c0 = s.po[1] != 0.0f && s.po[3] != 0.0f && fabsf((s.po[2] / s.po[3]) / (s.po[0] / s.po[1]) - 1.0f) < 0.1f;
    for (int i = 0; i < 4; i++) {
        uint32_t a = s.cam + OFF[i];
        ef(a, s.po[i] * (i < 2 || c0 ? f : 1.0f));
        s.pw[i] = psp_l32(a);
    }
}

// Power Impact camera (SZ): close shot of the locked hands, then a wide side shot of both with their auras. Every view copy takes it
// (all fighters, local, LAN and online); local only, the fighters' cameras stay untouched
static bool pw_cam(const Ctx& c, uint32_t pe, uint32_t pa) {
    if (!pwc_on || !pw_shared()) { pwc_on = false; return false; }
    float A[3], B[3], M[3];
    bc_look(pwc_a, A); bc_look(pwc_b, B);
    for (int i = 0; i < 3; i++) M[i] = (A[i] + B[i]) * 0.5f;
    float h = std::max(bc_h(pwc_a), bc_h(pwc_b)), dx = B[0] - A[0], dz = B[2] - A[2], l = sqrtf(dx * dx + dz * dz);
    float ux = l > 0.01f ? dx / l : 0.0f, uz = l > 0.01f ? dz / l : 1.0f, nx = uz, nz = -ux;
    if (pwc_side == 0.0f) {
        pwc_side = (lf(pe) - M[0]) * nx + (lf(pe + 8) - M[2]) * nz >= 0.0f ? 1.0f : -1.0f;
        printf("power: camara del evento, altura %.1f, separacion %.1f, lado %.0f\n", h, l, pwc_side);
    }
    float t = (float)pwc_t / (battle60() ? 60.0f : 30.0f), side, back, up, ang = 0.0f;
    if (t < 1.2f) { float k = 1.0f - 0.15f * t / 1.2f; side = 0.75f * h * k; back = 0.35f * h * k; up = 0.1f * h; }
    else { side = 2.4f * h; back = 0.6f * h; up = 0.45f * h; ang = 0.15f * bc_cl((t - 1.2f) / 3.3f, 0.0f, 1.0f) * pwc_side; }
    float ox = nx * pwc_side * side - ux * back, oz = nz * pwc_side * side - uz * back, cs = cosf(ang), sn = sinf(ang);
    float eye[3] = {M[0] + ox * cs + oz * sn, M[1] - up, M[2] + oz * cs - ox * sn};
    float lim = bc_gf(c, 0x089B7440u), le = bc_lxz(eye);
    if (lim > 1.0f && lim < le) { eye[0] *= lim / le; eye[2] *= lim / le; }
    float d[3] = {M[0] - eye[0], M[1] - eye[1], M[2] - eye[2]}, len = bc_len(d);
    if (len < 0.001f) return false;
    for (float& v : d) v = bc_cl(v / len, -1.0f, 1.0f);
    for (int i = 0; i < 3; i++) ef(pe + 4 * i, eye[i]);
    ef(pa, asinf(-d[1])); ef(pa + 4, atan2f(d[0], d[2])); ef(pa + 8, 0.0f);
    return true;
}

// 0x0898F130(slot, eye*, angles*): view copy of the fighter camera; the BT3 shadow camera replaces it while it is live
static void bc_wrap(Ctx& c, void (*orig)(Ctx&)) {
    uint32_t slot = c.r[4], pe = c.r[5], pa = c.r[6];
    orig(c);
    if (slot >= 8 || !pe || !pa) return;
    ChrCamS& s = bc_st[slot];
    uint32_t cam = pe - 0x260u;
    bool use = bc_on && s.live && psp_l32(0x08A78E14u) - s.at <= 3u;
    if (!use) {
        if (s.cam) bc_mats(s, 1.0f);
        if (!bc_on) s.live = false;
        s.cam = 0;
        pw_cam(c, pe, pa);
        return;
    }
    if (s.cam != cam) { s.cam = cam; for (int i = 0; i < 4; i++) s.pw[i] = ~psp_l32(cam + (i < 2 ? 0x80 + 0x14 * i : 0xC0 + 0x14 * (i - 2))); }
    for (int i = 0; i < 3; i++) { ef(pe + 4 * i, s.pos[i]); ef(pa + 4 * i, s.rot[i]); }
    bc_mats(s, bc_m5 > 0.5f ? CM_M5 / bc_m5 : 1.0f);
    pw_cam(c, pe, pa);
}
