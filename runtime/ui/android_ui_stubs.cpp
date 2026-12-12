// Android: the entry points that the PC window (ui/window.cpp, Win32 only) defines for the game hooks. The touch window
// (window_android.cpp) takes input; the PC-only features (local multiplayer assignment, cheat menu, button icon overlays,
// benchmark, voice menu) answer "off" until they exist on Android. Each default is what the callers already treat as
// "feature not active" on the PC (0, false, empty).
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#include "third_party/stb_image.h"

// input (input.h on the PC)
int input_charge_held() { return 0; }
int input_start_held() { return 0; }
uint32_t input_pd_code(int) { return 0; }
int input_wheel_on() { return 0; }
int input_wheel_open() { return 0; }
int input_wheel_page() { return 0; }
int input_wheel_dev() { return -1; }
uint32_t input_wheel_code(int) { return 0; }
int psp_input_cam(int) { return 0; }
bool psp_input_pad() { return false; }
float psp_input_rotate() { return 0.0f; }
void psp_input_viewer(float*, float*, float*, int*, int*, int*) {}
void psp_local_join(int) {}
void psp_local_manual(int) {}
int psp_local_free_pressed() { return 0; }
void psp_local_assign(int, int) {}
void psp_local_release(int) {}
void psp_local_remap(const int*) {}
int psp_local_dev(int, int*) { return -1; }

// button icons composed for the device in use (icons.h): none, the game keeps its own PSP button textures
std::atomic<uint32_t> psp_icon_gen{0};
int icons_glyph_of(uint32_t) { return 0; }
uint32_t icons_text(uint32_t) { return 0; }
uint32_t icons_glyph_table() { return 0; }
uint32_t icons_epoch(int) { return 0; }
void icons_bound(int) {}
int icons_page_of(const char*, const char*) { return -1; }
int icons_pages_n() { return 0; }
std::string icons_page_core(int, bool) { return std::string(); }
int icons_slot_page(int) { return -1; }
uint32_t icons_menu_code(int, int*) { return 0; }
bool icons_raster(uint32_t, int, int, int, std::vector<uint32_t>&) { return false; }
bool icons_compose(int, uint32_t, int, int, int, int, const uint32_t*, bool, int*, int*, const uint32_t**) { return false; }
bool icons_compose_as(int, uint32_t, int, int, int, int, const uint32_t*, bool, int, int) { return false; }

// overlays and menus of the PC window
void psp_cheat_menu() {}
int psp_cheat_take() { return 0; }
void psp_cheat_done() {}
int psp_ui_activity() { return 0; }
void psp_voice_store(const std::string&) {}
