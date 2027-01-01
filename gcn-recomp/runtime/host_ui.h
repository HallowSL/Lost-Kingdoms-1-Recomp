#pragma once
// What the desktop frontend's settings and a game's own hooks tell each other. No SDL or GL
// here: the benchmark links it too, where nothing is ever set.
#include <atomic>
#include <cstdint>

namespace host_ui {
// ---- mouse camera ----
// The game's camera hook, on the guest thread, once per camera update: takes the mouse's
// travel since the last call, as radians and wheel notches, and marks the camera as live
// (the frontend captures the mouse only while it is). False when the mouse camera is off.
bool take_mouse(float* yaw, float* pitch, float* wheel);
void add_mouse(float yaw, float pitch, float wheel);   // the frontend's side
void set_mouse_camera(bool on);
bool camera_live();
// Everything the mouse has ever turned the camera by, and how much of it the game has taken.
// A picture drawn from a camera that had taken so much can be turned by the rest as it is
// shown, instead of the mouse waiting for the game's next frame (render_execute_smooth).
void mouse_total(double* yaw, double* pitch);
void mouse_taken(double* yaw, double* pitch);

// ---- a camera of the user's own, to fly anywhere ----
// The frontend asks for it and moves it; the game's glue puts it in place of the game's
// camera where the view is built (free_begin once, from where the game's stood, then
// free_view every time). Angles as the games have them: yaw to the right, pitch down.
bool free_on();
bool free_frozen();                // and the world is to be held still
bool free_no_sky();                // and the sky is to be left out
void free_set_sky(bool on);
void free_request(bool on);        // on: only while the game's camera is live
void free_set_freeze(bool on);
void free_begin(const float eye[3], float pitch, float yaw);
void free_view(float eye[3], float* pitch, float* yaw);
void free_move(float right, float up, float forward);
float free_wheel();                // notches since the last call
constexpr float kFreePitch = 1.5f;

// ---- choices of the game's own, for the settings menu's Game page ----
// The glue names them; the frontend shows them, keeps them in the settings file under `key`,
// and the glue reads the value.
struct Choice {
    const char* key;
    const char* label;
    const char* const* names;
    int count;
    std::atomic<int> value;
};
extern Choice g_choices[2];        // count 0: not there
extern const char* g_choices_note; // a line under them
extern void (*g_early)();           // the glue's, before the settings are read: to add to the choices

// ---- a row of ours at the end of the game's own Options menu ----
// The game's hook, once per frame of its Options screen: where the cursor is, which row is
// the last. Returns whether our row has the focus, for the game to unhighlight its own.
bool options_tick(int cursor, int last);
struct Options { bool open; int cursor, last; bool focus; };
Options options_state();
void options_set_focus(bool on);

// ---- the guest held still while the settings are open ----
extern std::atomic<bool> g_hold;

// How a game's Options rows look, for our row to match: set by the game's glue, in the
// game's 640x480 picture.
struct RowStyle {
    float x, w, y0, pitch, h;      // the bar; row i's centre is y0 + i * pitch
    uint32_t bar_l, bar_r, sel_l, sel_r, text, text_sel;   // RGBA
    float text_h;
    bool centred;
    const char* label;
};
extern RowStyle g_row;
extern bool g_app;          // the game is a stage for an app of ours: its own 2D is never shown
extern float g_lift;         // the finished picture's gamma: under 1 brings up the dark
extern double g_cpu_scale;   // how much faster than the console's the guest's CPU is
extern float g_pitch_lo, g_pitch_hi;   // how far the mouse may tilt the camera
extern bool g_half_rate;    // the game draws at 30: offer to smooth it
}  // namespace host_ui
