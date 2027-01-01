#include "host_ui.h"
#include <algorithm>
#include <cmath>
#include <mutex>

extern std::atomic<uint32_t> g_vi_retrace_count;

namespace host_ui {
static std::mutex g_m;
static float g_yaw, g_pitch, g_wheel;
static double g_total_yaw, g_total_pitch, g_taken_yaw, g_taken_pitch;
static std::atomic<bool> g_mouse_on{false};
static std::atomic<uint32_t> g_cam_seen{0}, g_opt_seen{0};
static std::atomic<int> g_opt_cursor{0}, g_opt_last{0};
static std::atomic<bool> g_opt_focus{false};
std::atomic<bool> g_hold{false};
static std::atomic<bool> g_free{false}, g_freeze{true}, g_sky{true}, g_free_begun{false};
static float g_free_eye[3], g_free_pitch, g_free_yaw, g_free_wheel;
RowStyle g_row{};
Choice g_choices[2];
const char* g_choices_note = nullptr;
void (*g_early)() = nullptr;
bool g_half_rate = false;
float g_lift = 1.0f;
bool g_app = false;
float g_pitch_lo = 0.0f, g_pitch_hi = 1.5f;
double g_cpu_scale = 1.0;

void set_mouse_camera(bool on) { g_mouse_on = on; }
void add_mouse(float yaw, float pitch, float wheel) {
    std::lock_guard<std::mutex> lk(g_m);
    if (g_free) {
        g_free_yaw = std::remainder(g_free_yaw + yaw, 6.2831853f);
        g_free_pitch = std::clamp(g_free_pitch + pitch, -kFreePitch, kFreePitch);
        g_free_wheel += wheel;
        g_total_yaw += yaw; g_total_pitch += pitch;
        return;
    }
    g_yaw += yaw; g_pitch += pitch; g_wheel += wheel;
    g_total_yaw += yaw; g_total_pitch += pitch;
}
bool take_mouse(float* yaw, float* pitch, float* wheel) {
    g_cam_seen = g_vi_retrace_count.load() + 1;
    if (g_free) return false;
    std::lock_guard<std::mutex> lk(g_m);
    *yaw = g_yaw; *pitch = g_pitch; *wheel = g_wheel;
    g_yaw = g_pitch = g_wheel = 0.0f;
    g_taken_yaw = g_total_yaw; g_taken_pitch = g_total_pitch;
    return g_mouse_on;
}
void mouse_total(double* yaw, double* pitch) {
    std::lock_guard<std::mutex> lk(g_m);
    *yaw = g_total_yaw; *pitch = g_total_pitch;
}
void mouse_taken(double* yaw, double* pitch) {
    std::lock_guard<std::mutex> lk(g_m);
    *yaw = g_taken_yaw; *pitch = g_taken_pitch;
}
static bool recent(uint32_t seen, uint32_t fields) { return seen && g_vi_retrace_count.load() + 1 - seen <= fields; }
bool camera_live() { return recent(g_cam_seen, 12); }

bool free_on() {
    // The game took its camera away while the world ran on: a door, a death, a cutscene.
    if (g_free && !g_freeze && g_free_begun && !recent(g_cam_seen, 90)) free_request(false);
    return g_free;
}
bool free_frozen() { return g_free && g_free_begun && g_freeze; }
void free_set_freeze(bool on) { g_cam_seen = g_vi_retrace_count.load() + 1; g_freeze = on; }
bool free_no_sky() { return g_free && g_free_begun && !g_sky; }
void free_set_sky(bool on) { g_sky = on; }
void free_request(bool on) {
    if (on && !camera_live()) return;
    if (!on) g_cam_seen = g_vi_retrace_count.load() + 1;
    if (on != g_free) g_free_begun = false;
    g_free = on;
}
void free_begin(const float eye[3], float pitch, float yaw) {
    std::lock_guard<std::mutex> lk(g_m);
    for (int i = 0; i < 3; i++) g_free_eye[i] = eye[i];
    g_free_pitch = std::clamp(pitch, -kFreePitch, kFreePitch);
    g_free_yaw = yaw;
    g_free_wheel = 0;
    g_free_begun = true;
}
void free_view(float eye[3], float* pitch, float* yaw) {
    std::lock_guard<std::mutex> lk(g_m);
    for (int i = 0; i < 3; i++) eye[i] = g_free_eye[i];
    *pitch = g_free_pitch; *yaw = g_free_yaw;
    g_taken_yaw = g_total_yaw; g_taken_pitch = g_total_pitch;
}
void free_move(float right, float up, float forward) {
    std::lock_guard<std::mutex> lk(g_m);
    if (!g_free_begun) return;
    const float sy = sinf(g_free_yaw), cy = cosf(g_free_yaw), sp = sinf(g_free_pitch), cp = cosf(g_free_pitch);
    g_free_eye[0] += right * cy + forward * cp * sy;
    g_free_eye[1] += up - forward * sp;
    g_free_eye[2] += right * sy - forward * cp * cy;
}
float free_wheel() {
    std::lock_guard<std::mutex> lk(g_m);
    const float w = g_free_wheel;
    g_free_wheel = 0;
    return w;
}

bool options_tick(int cursor, int last) {
    g_opt_cursor = cursor;
    g_opt_last = last;
    if (!recent(g_opt_seen, 8)) g_opt_focus = false;   // just opened
    g_opt_seen = g_vi_retrace_count.load() + 1;
    return g_opt_focus;
}
Options options_state() {
    const bool open = recent(g_opt_seen, 8);
    return {open, g_opt_cursor, g_opt_last, open && g_opt_focus};
}
void options_set_focus(bool on) { g_opt_focus = on; }
}  // namespace host_ui
