// The desktop frontend's settings: the file, the menu, the bindings, and the last stage of
// the picture. See settings.h.
#include "settings.h"
#include "runtime.h"
#include "host_ui.h"
#include "app_ui.h"
#include "platform.h"
#include "gx/render_gl.h"
#include "gx/gl.h"
#include "ui/font_data.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

bool save_window_png(const char* path, int w, int h);

namespace settings {
// ---------------------------------------------------------------------------
// Values
// ---------------------------------------------------------------------------
enum Mode { Windowed, Borderless, Fullscreen };
enum AA { AAOff, AAFxaa, AASsaa, AASsaaFxaa };
static struct Values {
    int mode = Windowed;
    int win_w = 1280, win_h = 960;     // the window
    int full_w = 0, full_h = 0;        // exclusive fullscreen; 0: the desktop's
    bool wide = false;
    int scale = 2;                     // of 640x480
    int aa = AAFxaa;
    bool vsync = false;
    bool smooth = true;                // pictures between a 30 fps game's
    bool mouse_cam = true;
    int sens = 10;                     // tenths
    bool invert_y = false, invert_x = false;
    bool free_freeze = true, free_hud = false, free_fog = false, free_sky = true;   // the free camera's
    int free_speed = 12000;            // units a second
} V;

enum Action { SUp, SDown, SLeft, SRight, BA, BB, BX, BY, BZ, BL, BR, BStart, DUp, DDown, DLeft, DRight, CUp, CDown, CLeft, CRight, Free, kActions };
static const char* const kNames[kActions] = {
    "Move up", "Move down", "Move left", "Move right", "A button", "B button", "X button", "Y button", "Z button",
    "L button", "R button", "Start", "D-pad up", "D-pad down", "D-pad left", "D-pad right",
    "Camera up", "Camera down", "Camera left", "Camera right", "Free camera"};
static const char* const kIds[kActions] = {"up", "down", "left", "right", "a", "b", "x", "y", "z", "l", "r", "start",
    "dpad_up", "dpad_down", "dpad_left", "dpad_right", "cam_up", "cam_down", "cam_left", "cam_right", "free_camera"};
static const uint16_t kPadBit[kActions] = {0, 0, 0, 0, PAD_A, PAD_B, PAD_X, PAD_Y, PAD_Z, PAD_L, PAD_R, PAD_START,
    PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, 0, 0, 0, 0, 0};

// A binding: 0 none, a scancode, kMouse + button, kPad + button, kAxis + trigger axis.
static constexpr int kMouse = 1000, kPad = 2000, kAxis = 2100;
struct Binds { int key[kActions][2]; int pad[kActions]; };
static Binds default_binds() {
    Binds b{};
    auto k = [&](int a, int x, int y = 0) { b.key[a][0] = x; b.key[a][1] = y; };
    k(SUp, SDL_SCANCODE_W, SDL_SCANCODE_UP); k(SDown, SDL_SCANCODE_S, SDL_SCANCODE_DOWN);
    k(SLeft, SDL_SCANCODE_A, SDL_SCANCODE_LEFT); k(SRight, SDL_SCANCODE_D, SDL_SCANCODE_RIGHT);
    k(BA, SDL_SCANCODE_SPACE, kMouse + SDL_BUTTON_LEFT); k(BB, SDL_SCANCODE_LSHIFT, kMouse + SDL_BUTTON_RIGHT);
    k(BX, SDL_SCANCODE_E); k(BY, SDL_SCANCODE_Q); k(BZ, SDL_SCANCODE_TAB, kMouse + SDL_BUTTON_MIDDLE);
    k(BL, SDL_SCANCODE_F); k(BR, SDL_SCANCODE_R); k(BStart, SDL_SCANCODE_RETURN);
    k(DUp, SDL_SCANCODE_1); k(DDown, SDL_SCANCODE_2); k(DLeft, SDL_SCANCODE_3); k(DRight, SDL_SCANCODE_4);
    k(CUp, SDL_SCANCODE_I); k(CDown, SDL_SCANCODE_K); k(CLeft, SDL_SCANCODE_J); k(CRight, SDL_SCANCODE_L);
    k(Free, SDL_SCANCODE_F2); b.pad[Free] = kPad + SDL_CONTROLLER_BUTTON_LEFTSTICK;
    b.pad[BA] = kPad + SDL_CONTROLLER_BUTTON_A; b.pad[BB] = kPad + SDL_CONTROLLER_BUTTON_X;
    b.pad[BX] = kPad + SDL_CONTROLLER_BUTTON_B; b.pad[BY] = kPad + SDL_CONTROLLER_BUTTON_Y;
    b.pad[BZ] = kPad + SDL_CONTROLLER_BUTTON_RIGHTSHOULDER; b.pad[BStart] = kPad + SDL_CONTROLLER_BUTTON_START;
    b.pad[BL] = kAxis + SDL_CONTROLLER_AXIS_TRIGGERLEFT; b.pad[BR] = kAxis + SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
    b.pad[DUp] = kPad + SDL_CONTROLLER_BUTTON_DPAD_UP; b.pad[DDown] = kPad + SDL_CONTROLLER_BUTTON_DPAD_DOWN;
    b.pad[DLeft] = kPad + SDL_CONTROLLER_BUTTON_DPAD_LEFT; b.pad[DRight] = kPad + SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
    return b;
}
static Binds B = default_binds();

static std::string bind_name(int b) {
    if (!b) return "-";
    if (b >= kAxis) return b == kAxis + SDL_CONTROLLER_AXIS_TRIGGERLEFT ? "Left trigger" : "Right trigger";
    if (b >= kPad) {
        static const char* const n[] = {"A", "B", "X", "Y", "Back", "Guide", "Start", "Left stick", "Right stick", "LB", "RB",
                                        "D-pad up", "D-pad down", "D-pad left", "D-pad right"};
        return b - kPad < 15 ? n[b - kPad] : "Button " + std::to_string(b - kPad);
    }
    if (b >= kMouse) {
        static const char* const n[] = {"", "Left mouse", "Middle mouse", "Right mouse", "Mouse 4", "Mouse 5"};
        return b - kMouse <= 5 ? n[b - kMouse] : "Mouse " + std::to_string(b - kMouse);
    }
    const char* s = SDL_GetScancodeName((SDL_Scancode)b);
    return *s ? s : "Key " + std::to_string(b);
}

static std::string g_path;
static void save() {
    const std::string tmp = g_path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "w");
    if (!f) return;
    fprintf(f, "mode=%d\nwindow=%dx%d\nfullscreen=%dx%d\nwide=%d\nscale=%d\naa=%d\nvsync=%d\nsmooth=%d\nmouse_camera=%d\nsensitivity=%d\ninvert_y=%d\ninvert_x=%d\nfree_freeze=%d\nfree_hud=%d\nfree_fog=%d\nfree_sky=%d\nfree_speed=%d\n",
            V.mode, V.win_w, V.win_h, V.full_w, V.full_h, V.wide, V.scale, V.aa, V.vsync, V.smooth, V.mouse_cam, V.sens, V.invert_y, V.invert_x, V.free_freeze, V.free_hud, V.free_fog, V.free_sky, V.free_speed);
    for (const host_ui::Choice& c : host_ui::g_choices) if (c.count) fprintf(f, "%s=%d\n%s_name=%s\n", c.key, c.value.load(), c.key, c.names[c.value]);
    fprintf(f, "# bindings: two for the keyboard and mouse, one for the controller (0: none)\n");
    for (int i = 0; i < kActions; i++) fprintf(f, "bind_%s=%d,%d,%d\n", kIds[i], B.key[i][0], B.key[i][1], B.pad[i]);
    const bool ok = fclose(f) == 0;
    if (ok) plat_replace_file(tmp.c_str(), g_path.c_str());
}

void load(const char* path) {
    g_path = path;
    if (host_ui::g_app) { V.wide = true; V.win_h = 720; V.mouse_cam = false; }
    FILE* f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        int a, b, c;
        auto flag = [&](const char* k, bool& v) { char fmt[40]; snprintf(fmt, sizeof fmt, "%s=%%d", k); if (sscanf(line, fmt, &a) == 1) v = a != 0; };
        auto num = [&](const char* k, int& v, int lo, int hi) { char fmt[40]; snprintf(fmt, sizeof fmt, "%s=%%d", k); if (sscanf(line, fmt, &a) == 1) v = std::clamp(a, lo, hi); };
        num("mode", V.mode, 0, 2); num("scale", V.scale, 1, 8); num("aa", V.aa, 0, 3); num("sensitivity", V.sens, 1, 50);
        flag("wide", V.wide); flag("vsync", V.vsync); flag("smooth", V.smooth); flag("mouse_camera", V.mouse_cam);
        flag("invert_y", V.invert_y); flag("invert_x", V.invert_x);
        for (host_ui::Choice& c : host_ui::g_choices) if (c.count) { int v = c.value; num(c.key, v, 0, c.count - 1); c.value = v;
            // By name too: what there is to choose from may have changed since.
            if (const size_t k = strlen(c.key); !strncmp(line, c.key, k) && !strncmp(line + k, "_name=", 6)) { std::string n = line + k + 6; while (!n.empty() && (n.back() == '\n' || n.back() == '\r')) n.pop_back(); int at = -1; for (int i = 0; i < c.count; i++) if (n == c.names[i] && (at < 0 || i == c.value)) at = i; c.value = std::max(at, 0); } }
        flag("free_freeze", V.free_freeze); flag("free_hud", V.free_hud); flag("free_fog", V.free_fog); flag("free_sky", V.free_sky); num("free_speed", V.free_speed, 500, 400000);
        if (sscanf(line, "window=%dx%d", &a, &b) == 2 && a >= 320 && b >= 240 && a <= 16384 && b <= 16384) { V.win_w = a; V.win_h = b; }
        if (sscanf(line, "fullscreen=%dx%d", &a, &b) == 2 && a >= 0 && b >= 0) { V.full_w = a; V.full_h = b; }
        for (int i = 0; i < kActions; i++) {
            char fmt[48];
            snprintf(fmt, sizeof fmt, "bind_%s=%%d,%%d,%%d", kIds[i]);
            if (sscanf(line, fmt, &a, &b, &c) == 3) {
                auto key_ok = [](int v) { return v >= 0 && (v < SDL_NUM_SCANCODES || (v > kMouse && v < kMouse + 32)); };
                if (key_ok(a) && key_ok(b)) { B.key[i][0] = a; B.key[i][1] = b; }
                if (c == 0 || (c >= kPad && c < kAxis + SDL_CONTROLLER_AXIS_MAX)) B.pad[i] = c;
            }
        }
    }
    fclose(f);
}

// Supersampling past twice the window's own resolution is work nobody sees.
static int g_out_h;
static int render_scale() {
    if (V.aa != AASsaa && V.aa != AASsaaFxaa) return V.scale;
    const int h = g_out_h ? g_out_h : V.win_h;
    return std::clamp((2 * h + 479) / 480, V.scale, std::max(V.scale, std::min(8, V.scale * 2)));
}
int initial_scale(int) { return render_scale(); }
void window_size(int* w, int* h) { *w = V.win_w; *h = V.win_h; }
Uint32 window_flags() { return V.mode == Borderless ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0; }

// ---------------------------------------------------------------------------
// Applying them
// ---------------------------------------------------------------------------
static SDL_Window* g_win;
static bool g_open, g_quit;
static bool g_wait_release;    // input held as the menu closed is not the game's
static bool g_captured;
static Uint32 g_focus_at;
static Uint32 g_still_until;     // the pointer jumping as the window changes is not the user's

static void apply_display() {
    if (!g_win || (SDL_GetWindowFlags(g_win) & SDL_WINDOW_HIDDEN)) return;
    g_still_until = SDL_GetTicks() + 700;
    if (V.mode == Fullscreen) {
        SDL_DisplayMode want{}, got{};
        const int d = std::max(0, SDL_GetWindowDisplayIndex(g_win));
        SDL_GetDesktopDisplayMode(d, &want);
        if (V.full_w && V.full_h) { want.w = V.full_w; want.h = V.full_h; }
        if (SDL_GetClosestDisplayMode(d, &want, &got)) SDL_SetWindowDisplayMode(g_win, &got);
        if (SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN) SDL_SetWindowFullscreen(g_win, 0);
        SDL_SetWindowFullscreen(g_win, SDL_WINDOW_FULLSCREEN);
    } else if (V.mode == Borderless) {
        SDL_SetWindowFullscreen(g_win, SDL_WINDOW_FULLSCREEN_DESKTOP);
    } else {
        SDL_SetWindowFullscreen(g_win, 0);
        SDL_RestoreWindow(g_win);
        SDL_SetWindowSize(g_win, V.win_w, V.win_h);
        SDL_SetWindowPosition(g_win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
}
static void apply_render() {
    gx::render_set_wide(V.wide);
    gx::render_set_smooth(V.smooth && host_ui::g_half_rate);
    gx::render_set_internal_scale(render_scale());
    SDL_GL_SetSwapInterval(V.vsync ? 1 : 0);
    host_ui::set_mouse_camera(V.mouse_cam);
    host_ui::free_set_freeze(V.free_freeze);
    host_ui::free_set_sky(V.free_sky);
}

static void set_open(bool on) {
    g_open = on;
    g_still_until = SDL_GetTicks() + 300;
    host_ui::g_hold = on;
    if (!on) { g_wait_release = true; save(); }
}
bool menu_open() { return g_open; }
bool quit_requested() { return g_quit; }

// ---------------------------------------------------------------------------
// The menu's pages
// ---------------------------------------------------------------------------
struct Item {
    std::string label, value, value2;
    int kind;                      // 0 a choice (left/right), 1 a button, 2 key binding, 3 pad binding
    int id;
};
enum Id { IdMode, IdSize, IdAspect, IdScale, IdAA, IdVsync, IdSmooth, IdMouse, IdSens, IdInvY, IdInvX, IdFree, IdFreeze, IdFreeHud, IdFreeFog, IdFreeSky, IdChoice0, IdChoice1, IdReset, IdClose, IdQuit };
static const char* const kTabs[] = {"Display", "Camera", "Game", "Keyboard & mouse", "Controller"};
enum Tab { TabDisplay, TabCamera, TabGame, TabKeys, TabPad, kTabCount };
static int tabs() { return host_ui::g_app ? 1 : kTabCount; }   // an app has no use for the pad's
static int g_tab, g_sel, g_slot, g_scroll;
static int g_binding = -1;         // the action waiting for a key, a button
static Uint32 g_bind_at;

struct Size { int w, h; };
static std::vector<Size> sizes() {
    std::vector<Size> v;
    const int d = g_win ? std::max(0, SDL_GetWindowDisplayIndex(g_win)) : 0;
    if (V.mode == Fullscreen) {
        for (int i = 0, n = SDL_GetNumDisplayModes(d); i < n; i++) {
            SDL_DisplayMode m;
            if (SDL_GetDisplayMode(d, i, &m) == 0 && m.w >= 640 && m.h >= 480) v.push_back({m.w, m.h});
        }
    } else {
        SDL_Rect r{0, 0, 1920, 1080};
        SDL_GetDisplayBounds(d, &r);
        for (Size s : {Size{640, 480}, {800, 600}, {960, 720}, {1024, 768}, {1280, 720}, {1280, 960}, {1366, 768}, {1440, 1080},
                       {1600, 900}, {1600, 1200}, {1920, 1080}, {1920, 1440}, {2560, 1440}, {2880, 2160}, {3200, 1800}, {3840, 2160}})
            if (s.w <= r.w && s.h <= r.h) v.push_back(s);
    }
    std::sort(v.begin(), v.end(), [](Size a, Size b) { return a.w != b.w ? a.w < b.w : a.h < b.h; });
    v.erase(std::unique(v.begin(), v.end(), [](Size a, Size b) { return a.w == b.w && a.h == b.h; }), v.end());
    return v;
}
static std::string wxh(int w, int h) { return std::to_string(w) + " x " + std::to_string(h); }

static std::vector<Item> items() {
    std::vector<Item> v;
    auto choice = [&](const char* l, std::string val, int id) { v.push_back({l, std::move(val), "", 0, id}); };
    auto button = [&](const char* l, int id) { v.push_back({l, "", "", 1, id}); };
    if (g_tab == TabDisplay) {
        choice("Display mode", V.mode == Windowed ? "Windowed" : V.mode == Borderless ? "Borderless fullscreen" : "Fullscreen", IdMode);
        choice(V.mode == Windowed ? "Window size" : "Screen resolution",
               V.mode == Windowed ? wxh(V.win_w, V.win_h) : V.mode == Borderless || !V.full_w ? "Desktop" : wxh(V.full_w, V.full_h), IdSize);
        choice("Aspect ratio", V.wide ? "16:9 widescreen" : "4:3 original", IdAspect);
        choice("Render resolution", wxh(640 * V.scale, 480 * V.scale) + "  (" + std::to_string(V.scale) + "x)", IdScale);
        choice("Anti-aliasing", V.aa == AAOff ? "Off" : V.aa == AAFxaa ? "FXAA" : V.aa == AASsaa ? "SSAA 2x" : "SSAA 2x + FXAA", IdAA);
        choice("VSync", V.vsync ? "On" : "Off", IdVsync);
        if (host_ui::g_half_rate) choice("Smooth motion", V.smooth ? "On (60 fps)" : "Off (30 fps original)", IdSmooth);
    } else if (g_tab == TabGame) {
        for (int i = 0; i < 2; i++)
            if (const host_ui::Choice& c = host_ui::g_choices[i]; c.count) choice(c.label, c.names[c.value], IdChoice0 + i);
    } else if (g_tab == TabCamera) {
        choice("Mouse camera", V.mouse_cam ? "On" : "Off", IdMouse);
        char s[16];
        snprintf(s, sizeof s, "%.1f", V.sens / 10.0);
        choice("Mouse sensitivity", s, IdSens);
        choice("Invert up/down", V.invert_y ? "On" : "Off", IdInvY);
        choice("Invert left/right", V.invert_x ? "On" : "Off", IdInvX);
        choice(("Free camera  (" + bind_name(B.key[Free][0]) + ")").c_str(),
               host_ui::free_on() ? "On" : host_ui::camera_live() ? "Off" : "In a level only", IdFree);
        choice("   World while flying", V.free_freeze ? "Frozen" : "Running", IdFreeze);
        choice("   Show the game's HUD", V.free_hud ? "On" : "Off", IdFreeHud);
        choice("   Show fog", V.free_fog ? "On" : "Off", IdFreeFog);
        choice("   Show skybox", V.free_sky ? "On" : "Off", IdFreeSky);
    } else {
        for (int i = 0; i < kActions; i++) {
            if (g_tab == TabPad && !kPadBit[i] && i != Free) continue;   // the sticks are the sticks
            if (g_tab == TabKeys) v.push_back({kNames[i], bind_name(B.key[i][0]), bind_name(B.key[i][1]), 2, i});
            else v.push_back({kNames[i], bind_name(B.pad[i]), "", 3, i});
        }
        button("Reset these to defaults", IdReset);
    }
    button("Back to game", IdClose);
    button("Quit to desktop", IdQuit);
    return v;
}

static Uint32 g_free_told;          // when the free camera's keys were put on the screen
static void toggle_free() {
    host_ui::free_request(!host_ui::free_on());
    g_free_told = host_ui::free_on() ? SDL_GetTicks() : 0;
}
static void change(const Item& it, int dir) {
    if (it.kind != 0) return;
    auto cycle = [&](int& v, int n) { v = (v + dir + n) % n; };
    switch (it.id) {
    case IdMode: cycle(V.mode, 3); apply_display(); break;
    case IdSize: {
        if (V.mode == Borderless) break;
        auto v = sizes();
        if (v.empty()) break;
        int& w = V.mode == Windowed ? V.win_w : V.full_w;
        int& h = V.mode == Windowed ? V.win_h : V.full_h;
        int at = -1;
        for (size_t i = 0; i < v.size(); i++) if (v[i].w == w && v[i].h == h) at = (int)i;
        if (at < 0) at = dir > 0 ? -1 : (int)v.size();
        at = (at + dir + (int)v.size()) % (int)v.size();
        w = v[at].w; h = v[at].h;
        apply_display();
        break;
    }
    case IdAspect: V.wide = !V.wide; break;
    case IdScale: V.scale = std::clamp(V.scale + dir, 1, 8); break;
    case IdAA: cycle(V.aa, 4); break;
    case IdVsync: V.vsync = !V.vsync; break;
    case IdSmooth: V.smooth = !V.smooth; break;
    case IdMouse: V.mouse_cam = !V.mouse_cam; break;
    case IdSens: V.sens = std::clamp(V.sens + dir, 1, 50); break;
    case IdInvY: V.invert_y = !V.invert_y; break;
    case IdInvX: V.invert_x = !V.invert_x; break;
    case IdFree: toggle_free(); break;
    case IdFreeze: V.free_freeze = !V.free_freeze; break;
    case IdFreeHud: V.free_hud = !V.free_hud; break;
    case IdChoice0: case IdChoice1: {
        host_ui::Choice& c = host_ui::g_choices[it.id - IdChoice0];
        c.value = (c.value + dir + c.count) % c.count;
        break;
    }
    case IdFreeFog: V.free_fog = !V.free_fog; break;
    case IdFreeSky: V.free_sky = !V.free_sky; break;
    }
    apply_render();
}
static void activate(const Item& it) {
    if (it.kind == 0) change(it, 1);
    else if (it.kind >= 2) { g_binding = it.id; g_bind_at = SDL_GetTicks(); }
    else if (it.id == IdClose) set_open(false);
    else if (it.id == IdQuit) { save(); host_ui::g_hold = false; g_quit = true; }
    else if (it.id == IdReset) {
        const Binds d = default_binds();
        if (g_tab == TabKeys) memcpy(B.key, d.key, sizeof B.key);
        else memcpy(B.pad, d.pad, sizeof B.pad);
    }
}
static void set_bind(int code) {
    const bool pad = g_tab == TabPad;
    for (int i = 0; code && i < kActions; i++) {   // one use each
        if (pad) { if (B.pad[i] == code) B.pad[i] = 0; }
        else for (int& k : B.key[i]) if (k == code) k = 0;
    }
    (pad ? B.pad[g_binding] : B.key[g_binding][g_slot]) = code;
    g_binding = -1;
}

enum Nav { NUp, NDown, NLeft, NRight, NOk, NBack, NPrev, NNext };
static void nav(Nav n) {
    auto v = items();
    const int c = (int)v.size();
    g_sel = std::clamp(g_sel, 0, c - 1);
    switch (n) {
    case NUp: g_sel = (g_sel + c - 1) % c; break;
    case NDown: g_sel = (g_sel + 1) % c; break;
    case NLeft: if (v[g_sel].kind == 2) g_slot = 0; else change(v[g_sel], -1); break;
    case NRight: if (v[g_sel].kind == 2) g_slot = 1; else change(v[g_sel], 1); break;
    case NOk: activate(v[g_sel]); break;
    case NBack: set_open(false); break;
    case NPrev: g_tab = (g_tab + tabs() - 1) % tabs(); g_sel = g_scroll = 0; break;
    case NNext: g_tab = (g_tab + 1) % tabs(); g_sel = g_scroll = 0; break;
    }
}

// ---------------------------------------------------------------------------
// Drawing: solid and textured quads, one shader
// ---------------------------------------------------------------------------
struct Vtx { float x, y, u, v; uint32_t c; };
static std::vector<Vtx> g_vtx;
static GLuint g_ui_prog, g_post_prog, g_font, g_vao, g_vbo, g_post_vao, g_post_fbo, g_post_tex;
static int g_post_w, g_post_h, g_w, g_h;
struct Rect { float x, y, w, h; };
struct Hit { Rect r; int tab, item, slot; };
static std::vector<Hit> g_hits;

static uint32_t rgba(uint32_t c) { return SDL_SwapBE32(c); }   // 0xRRGGBBAA to bytes in order
static void quad(Rect r, float u0, float v0, float u1, float v1, uint32_t cl, uint32_t cr) {
    const uint32_t a = rgba(cl), b = rgba(cr);
    const Vtx q[4] = {{r.x, r.y, u0, v0, a}, {r.x + r.w, r.y, u1, v0, b}, {r.x, r.y + r.h, u0, v1, a}, {r.x + r.w, r.y + r.h, u1, v1, b}};
    for (int i : {0, 1, 2, 2, 1, 3}) g_vtx.push_back(q[i]);
}
static void box(Rect r, uint32_t cl, uint32_t cr) { quad(r, -1, -1, -1, -1, cl, cr); }
static void box(Rect r, uint32_t c) { box(r, c, c); }
static float text_width(const std::string& s, float h) {
    float w = 0;
    for (unsigned char ch : s) if (ch >= 32 && ch < 127) w += kFontGlyphs[ch - 32].adv;
    return w * h / kFontLine;
}
static void text(const std::string& s, float x, float y, float h, uint32_t c) {
    const float k = h / kFontLine;
    for (unsigned char ch : s) {
        if (ch < 32 || ch >= 127) continue;
        const FontGlyph& g = kFontGlyphs[ch - 32];
        quad({x, y, (g.w + 2) * k, h}, (float)g.x / kFontW, (float)g.y / kFontH, (float)(g.x + g.w + 2) / kFontW, (float)(g.y + kFontLine) / kFontH, c, c);
        x += g.adv * k;
    }
}

static GLuint g_art;
static void draw_vtx() {
    if (g_vtx.empty()) return;
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(g_ui_prog);
    glUniform2f(glGetUniformLocation(g_ui_prog, "u_size"), (float)g_w, (float)g_h);
    glUniform1i(glGetUniformLocation(g_ui_prog, "u_font"), 0);
    glUniform1i(glGetUniformLocation(g_ui_prog, "u_art"), g_art ? 1 : 0);
    GLint was = 0, smp = 0;
    if (g_art) {
        glActiveTexture(GL_TEXTURE1);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
        glGetIntegerv(GL_SAMPLER_BINDING, &smp);
        glBindSampler(1, 0);
        glBindTexture(GL_TEXTURE_2D, g_art);
        glActiveTexture(GL_TEXTURE0);
    }
    glBindTexture(GL_TEXTURE_2D, g_font);
    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(g_vtx.size() * sizeof(Vtx)), g_vtx.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)g_vtx.size());
    glDisable(GL_BLEND);
    if (g_art) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, (GLuint)was);
        glBindSampler(1, (GLuint)smp);
        glActiveTexture(GL_TEXTURE0);
    }
}

static GLuint program(const char* vs, const char* fs) {
    auto comp = [](GLenum t, const char* s) {
        GLuint sh = glCreateShader(t);
        glShaderSource(sh, 1, &s, nullptr);
        glCompileShader(sh);
        GLint ok = 0;
        glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[1024]; glGetShaderInfoLog(sh, sizeof log, nullptr, log); fprintf(stderr, "settings shader: %s\n", log); }
        return sh;
    };
    GLuint p = glCreateProgram(), a = comp(GL_VERTEX_SHADER, vs), b = comp(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, a); glAttachShader(p, b);
    glLinkProgram(p);
    glDeleteShader(a); glDeleteShader(b);
    return p;
}
static void gl_init() {
    // The renderer may leave user clip planes enabled; both shaders write them.
    g_ui_prog = program(R"(#version 330 core
layout(location=0) in vec2 a_pos; layout(location=1) in vec2 a_uv; layout(location=2) in vec4 a_col;
uniform vec2 u_size; out vec2 v_uv; out vec4 v_col; out float gl_ClipDistance[6];
void main() { v_uv = a_uv; v_col = a_col; gl_Position = vec4(a_pos / u_size * vec2(2, -2) + vec2(-1, 1), 0, 1);
    for (int i = 0; i < 6; i++) gl_ClipDistance[i] = 1.0; })",
        R"(#version 330 core
in vec2 v_uv; in vec4 v_col; uniform sampler2D u_font; uniform sampler2D u_art; out vec4 o;
void main() { o = v_col; vec4 a = textureLod(u_art, v_uv - 2.0, 0.0); float f = texture(u_font, v_uv).r;
    if (v_uv.x >= 2.0) o *= a; else if (v_uv.x >= 0.0) o.a *= f; })");
    g_post_prog = program(R"(#version 330 core
out vec2 v_uv; out float gl_ClipDistance[6];
void main() { v_uv = vec2(gl_VertexID & 1, gl_VertexID >> 1); gl_Position = vec4(v_uv * 2.0 - 1.0, 0, 1);
    for (int i = 0; i < 6; i++) gl_ClipDistance[i] = 1.0; })",
        // Edge smoothing in the manner of FXAA: where the luma around a pixel varies enough,
        // blend along the edge's direction, falling back to the narrower blend when the wide
        // one has picked up something from outside the edge.
        R"(#version 330 core
in vec2 v_uv; uniform sampler2D u_src; uniform vec2 u_px; uniform int u_fxaa; uniform float u_lift; out vec4 o;
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
void smooth_edges();
void main() { smooth_edges(); if (u_lift != 1.0) o.rgb = pow(max(o.rgb, vec3(0)), vec3(u_lift)); }
void smooth_edges() {
    vec3 m = texture(u_src, v_uv).rgb;
    o = vec4(m, 1.0);
    if (u_fxaa == 0) return;
    float nw = luma(texture(u_src, v_uv + vec2(-1, 1) * u_px).rgb), ne = luma(texture(u_src, v_uv + vec2(1, 1) * u_px).rgb);
    float sw = luma(texture(u_src, v_uv + vec2(-1, -1) * u_px).rgb), se = luma(texture(u_src, v_uv + vec2(1, -1) * u_px).rgb);
    float mm = luma(m), lo = min(mm, min(min(nw, ne), min(sw, se))), hi = max(mm, max(max(nw, ne), max(sw, se)));
    if (hi - lo < max(0.04, hi * 0.125)) return;
    vec2 d = vec2((sw + se) - (nw + ne), (nw + sw) - (ne + se));
    d.x = -d.x; d = vec2(d.x, d.y);
    d *= 1.0 / (min(abs(d.x), abs(d.y)) + max((nw + ne + sw + se) * 0.03125, 0.0078125));
    d = clamp(d, vec2(-8.0), vec2(8.0)) * u_px;
    vec3 a = 0.5 * (texture(u_src, v_uv + d * (1.0 / 3.0 - 0.5)).rgb + texture(u_src, v_uv + d * (2.0 / 3.0 - 0.5)).rgb);
    vec3 b = a * 0.5 + 0.25 * (texture(u_src, v_uv - d * 0.5).rgb + texture(u_src, v_uv + d * 0.5).rgb);
    float lb = luma(b);
    o.rgb = lb < lo || lb > hi ? a : b;
})");
    std::vector<uint8_t> px((size_t)kFontW * kFontH);
    size_t at = 0;
    for (size_t i = 0; i + 1 < sizeof kFontRle; i += 2)
        for (int n = kFontRle[i]; n > 0 && at < px.size(); n--) px[at++] = kFontRle[i + 1];
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &g_font);
    glBindTexture(GL_TEXTURE_2D, g_font);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kFontW, kFontH, 0, GL_RED, GL_UNSIGNED_BYTE, px.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenVertexArrays(1, &g_post_vao);
    glGenVertexArrays(1, &g_vao);
    glGenBuffers(1, &g_vbo);
    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)8);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (void*)16);
}

void attach(SDL_Window* win) {
    g_win = win;
    if (V.mode == Fullscreen) apply_display();
    apply_render();
}

void frame_target(SDL_Window* win) {
    SDL_GL_GetDrawableSize(win, &g_w, &g_h);
    if (g_w < 1 || g_h < 1) return;   // minimised
    if (!g_ui_prog) gl_init();
    if (g_w != g_post_w || g_h != g_post_h) {
        g_post_w = g_w; g_post_h = g_h;
        if (g_out_h != g_h) { g_out_h = g_h; gx::render_set_internal_scale(render_scale()); }
        glActiveTexture(GL_TEXTURE0);
        if (!g_post_tex) { glGenTextures(1, &g_post_tex); glGenFramebuffers(1, &g_post_fbo); }
        glBindTexture(GL_TEXTURE_2D, g_post_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, g_w, g_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, g_post_fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_post_tex, 0);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(1, 1, 1, 1);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        gx::render_set_output_fbo(g_post_fbo);
    }
}

static void draw_native_row() {
    const host_ui::Options o = host_ui::options_state();
    const host_ui::RowStyle& s = host_ui::g_row;
    if (!o.open || !s.label) return;
    float h = (float)g_h, w = h * 4 / 3;
    if (w > g_w) { w = (float)g_w; h = w * 3 / 4; }
    const float ox = (g_w - w) / 2, oy = (g_h - h) / 2, k = w / 640;
    const float cy = s.y0 + s.pitch * (o.last + 1);
    box({ox + s.x * k, oy + (cy - s.h / 2) * k, s.w * k, s.h * k}, o.focus ? s.sel_l : s.bar_l, o.focus ? s.sel_r : s.bar_r);
    const float th = s.text_h * k, tw = text_width(s.label, th);
    const float tx = ox + (s.centred ? s.x * k + (s.w * k - tw) / 2 : (s.x + 22) * k), ty = oy + cy * k - th * 0.52f;
    text(s.label, tx + 1.5f * k, ty + 1.5f * k, th, 0x000000C0);
    text(s.label, tx, ty, th, o.focus ? s.text_sel : s.text);
}

static void draw_menu() {
    g_hits.clear();
    auto v = items();
    g_sel = std::clamp(g_sel, 0, (int)v.size() - 1);
    box({0, 0, (float)g_w, (float)g_h}, 0x000000A0);
    const float ph = g_h * 0.9f, pw = std::min(g_w * 0.94f, ph * 1.32f), x = (g_w - pw) / 2, y = (g_h - ph) / 2;
    const float u = std::min(ph / 26.0f, pw / 34.0f);    // one row
    box({x, y, pw, ph}, 0x14161CF2);
    box({x, y, pw, u * 0.12f}, 0xB08A3CFF);
    text("Settings", x + u * 0.8f, y + u * 0.45f, u * 1.3f, 0xF2E3BCFF);
    float tx = x + u * 0.8f;
    const float ty = y + u * 2.1f;
    for (int i = 0; i < tabs(); i++) {
        const float w = text_width(kTabs[i], u * 0.95f) + u;
        const Rect r{tx, ty, w, u * 1.35f};
        box(r, i == g_tab ? 0x6B1F1FFF : 0x262A34FF);
        text(kTabs[i], tx + u * 0.5f, ty + u * 0.2f, u * 0.95f, i == g_tab ? 0xFFFFFFFF : 0xB8BCC8FF);
        g_hits.push_back({r, i, -1, 0});
        tx += w + u * 0.2f;
    }
    const float top = ty + u * 1.8f, bottom = y + ph - u * 1.7f, rh = u * 1.12f;
    const int fit = std::max(1, (int)((bottom - top) / rh));
    if (g_sel < g_scroll) g_scroll = g_sel;
    if (g_sel >= g_scroll + fit) g_scroll = g_sel - fit + 1;
    g_scroll = std::clamp(g_scroll, 0, std::max(0, (int)v.size() - fit));
    const float vx = x + pw * 0.44f, vw = pw * 0.56f - u * 0.8f;
    for (int i = g_scroll; i < (int)v.size() && i < g_scroll + fit; i++) {
        const Item& it = v[i];
        const float ry = top + (i - g_scroll) * rh, th = u * 0.92f, tyy = ry + rh * 0.06f;
        const Rect row{x + u * 0.6f, ry, pw - u * 1.2f, rh * 0.94f};
        const bool sel = i == g_sel;
        if (sel) box(row, 0x1F4A2AFF, 0x1F4A2A60);
        text(it.label, x + u * 0.9f, tyy, th, sel ? 0xFFFFFFFF : 0xD0D3DCFF);
        if (it.kind == 0) {
            const Rect l{vx, ry, u * 1.4f, rh * 0.94f}, r{vx + vw - u * 1.4f, ry, u * 1.4f, rh * 0.94f};
            text("<", l.x + u * 0.4f, tyy, th, 0xE0B65AFF);
            text(">", r.x + u * 0.5f, tyy, th, 0xE0B65AFF);
            text(it.value, vx + (vw - text_width(it.value, th)) / 2, tyy, th, 0xFFFFFFFF);
            g_hits.push_back({l, -1, i, -1});
            g_hits.push_back({row, -1, i, 1});
        } else if (it.kind >= 2) {
            const int n = it.kind == 2 ? 2 : 1;
            for (int s = 0; s < n; s++) {
                const Rect r{vx + s * vw / 2, ry + rh * 0.04f, vw / 2 - u * 0.2f, rh * 0.86f};
                const bool wait = g_binding == it.id && (it.kind == 3 || g_slot == s), cur = sel && (it.kind == 3 || g_slot == s);
                box(r, wait ? 0x8A2A2AFF : cur ? 0x3C4A66FF : 0x20242EFF);
                const std::string t = wait ? (it.kind == 3 ? "Press a button" : "Press a key") : s ? it.value2 : it.value;
                const float bh = std::min(th, th * (r.w - u * 0.4f) / std::max(1.0f, text_width(t, th)));
                text(t, r.x + (r.w - text_width(t, bh)) / 2, tyy + (th - bh) / 2, bh, 0xFFFFFFFF);
                g_hits.push_back({r, -1, i, s});
            }
        } else g_hits.push_back({row, -1, i, 0});
    }
    if (g_tab == TabGame && host_ui::g_choices_note)
        text(host_ui::g_choices_note, x + u * 0.9f, top + rh * (v.size() + 0.7f), u * 0.75f, 0x9A9FAEFF);
    if ((int)v.size() > fit) {
        const float bh = bottom - top, kh = bh * fit / v.size();
        box({x + pw - u * 0.45f, top, u * 0.15f, bh}, 0x262A34FF);
        box({x + pw - u * 0.45f, top + bh * g_scroll / v.size(), u * 0.15f, kh}, 0xB08A3CFF);
    }
    const char* help = g_binding >= 0 ? "Esc: cancel    Delete: clear"
                                      : "Arrows: choose and change    Enter: select    Tab: next page    Esc: back to the game";
    text(help, x + u * 0.9f, y + ph - u * 1.25f, u * 0.75f, 0x9A9FAEFF);
}

static Uint32 g_drawn_at;
bool wants_redraw() { return (g_open || app_ui::g_ui) && SDL_GetTicks() - g_drawn_at >= 16; }

void finish_frame(SDL_Window*) {
    g_drawn_at = SDL_GetTicks();
    if (!g_post_tex || g_w < 1 || g_h < 1) return;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
    glColorMask(1, 1, 1, 1);
    glViewport(0, 0, g_w, g_h);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, g_post_tex);
    glUseProgram(g_post_prog);
    glUniform1i(glGetUniformLocation(g_post_prog, "u_src"), 0);
    glUniform2f(glGetUniformLocation(g_post_prog, "u_px"), 1.0f / g_w, 1.0f / g_h);
    glUniform1i(glGetUniformLocation(g_post_prog, "u_fxaa"), V.aa == AAFxaa || V.aa == AASsaaFxaa);
    glUniform1f(glGetUniformLocation(g_post_prog, "u_lift"), host_ui::g_lift);
    glBindVertexArray(g_post_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    g_vtx.clear();
    if (app_ui::g_ui) app_ui::g_ui->draw(g_w, g_h);
    draw_native_row();
    if (g_free_told && host_ui::free_on() && !g_open && SDL_GetTicks() - g_free_told < 7000) {
        const std::string t = "Free camera:  " + bind_name(B.key[SUp][0]) + bind_name(B.key[SLeft][0]) + bind_name(B.key[SDown][0]) +
                              bind_name(B.key[SRight][0]) + " fly   Mouse look   E / Q up, down   Shift faster   Wheel speed   " +
                              bind_name(B.key[Free][0]) + " back to the game";
        const float h = g_h / 32.0f, w = text_width(t, h), k = std::min(1.0f, g_w * 0.92f / w);
        box({(g_w - w * k) / 2 - h, g_h - h * 2.6f, w * k + h * 2, h * 1.6f}, 0x000000A0);
        text(t, (g_w - w * k) / 2, g_h - h * 2.3f, h * k, 0xFFFFFFFF);
    }
    if (g_open) draw_menu();
    draw_vtx();
    // GCN_UI_SHOT=<file>: the window as shown, for checking the menu without a screen.
    static const char* shot = getenv("GCN_UI_SHOT");
    static int n;
    if (shot && ++n % 30 == 0) {
        char p[512];
        snprintf(p, sizeof p, "%s_%05d.png", shot, n);
        ::save_window_png(p, g_w, g_h);
    }
    glBindVertexArray(0);
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------
static const Hit* hit(int mx, int my) {
    int ww = 1, wh = 1;
    SDL_GetWindowSize(g_win, &ww, &wh);
    const float x = (float)mx * g_w / std::max(1, ww), y = (float)my * g_h / std::max(1, wh);
    for (auto& h : g_hits) if (x >= h.r.x && x < h.r.x + h.r.w && y >= h.r.y && y < h.r.y + h.r.h) return &h;
    return nullptr;
}

bool event(const SDL_Event& e) {
    if (e.type == SDL_WINDOWEVENT) {
        if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) g_focus_at = SDL_GetTicks();
        if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && V.mode == Windowed && g_win &&
            !(SDL_GetWindowFlags(g_win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED))) { V.win_w = e.window.data1; V.win_h = e.window.data2; }
        return false;
    }
    if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT)) {
        if (!e.key.repeat) { V.mode = V.mode == Windowed ? Borderless : Windowed; apply_display(); save(); }
        return true;
    }
    if (!g_open && app_ui::g_ui) {
        app_ui::Event a{};
        int ww = 1, wh = 1, mx = 0, my = 0;
        SDL_GetWindowSize(g_win, &ww, &wh);
        SDL_GetMouseState(&mx, &my);
        if (e.type == SDL_MOUSEMOTION) { a.kind = app_ui::Event::Move; mx = e.motion.x; my = e.motion.y; }
        else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
            a.kind = e.type == SDL_MOUSEBUTTONDOWN ? app_ui::Event::Down : app_ui::Event::Up;
            a.button = e.button.button; mx = e.button.x; my = e.button.y;
        } else if (e.type == SDL_MOUSEWHEEL) { a.kind = app_ui::Event::Wheel; a.wheel = e.wheel.preciseY; }
        else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (e.key.keysym.scancode == SDL_SCANCODE_F1) { set_open(true); return true; }
            a.kind = app_ui::Event::Key; a.key = e.key.keysym.sym;
        } else return false;
        a.x = (float)mx * g_w / std::max(1, ww); a.y = (float)my * g_h / std::max(1, wh);
        app_ui::g_ui->event(a);
        return true;
    }
    if (!g_open) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat &&
            (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE || e.key.keysym.scancode == SDL_SCANCODE_F1)) { set_open(true); return true; }
        if (e.type == SDL_MOUSEMOTION && g_captured) {
            const float k = 0.00025f * V.sens;
            host_ui::add_mouse(e.motion.xrel * k * (V.invert_x ? -1 : 1), e.motion.yrel * k * (V.invert_y ? -1 : 1), 0);
        }
        if (e.type == SDL_MOUSEWHEEL && g_captured) host_ui::add_mouse(0, 0, e.wheel.preciseY);
        return false;
    }
    if (g_binding >= 0) {
        const bool pad = g_tab == TabPad;
        if (e.type == SDL_KEYDOWN) {
            const int sc = e.key.keysym.scancode;
            if (sc == SDL_SCANCODE_ESCAPE) g_binding = -1;
            else if (sc == SDL_SCANCODE_DELETE) set_bind(0);
            else if (!pad && !e.key.repeat) set_bind(sc);
        } else if (e.type == SDL_MOUSEBUTTONDOWN && !pad && SDL_GetTicks() - g_bind_at > 150) set_bind(kMouse + e.button.button);
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && pad) set_bind(kPad + e.cbutton.button);
        else if (e.type == SDL_CONTROLLERAXISMOTION && pad && e.caxis.axis >= SDL_CONTROLLER_AXIS_TRIGGERLEFT && e.caxis.value > 16000) set_bind(kAxis + e.caxis.axis);
        return e.type != SDL_CONTROLLERDEVICEADDED && e.type != SDL_CONTROLLERDEVICEREMOVED && e.type != SDL_QUIT;
    }
    switch (e.type) {
    case SDL_KEYDOWN:
        switch (e.key.keysym.scancode) {
        case SDL_SCANCODE_UP: case SDL_SCANCODE_W: nav(NUp); break;
        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: nav(NDown); break;
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: nav(NLeft); break;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: nav(NRight); break;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: if (!e.key.repeat) nav(NOk); break;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F1: if (!e.key.repeat) nav(NBack); break;
        case SDL_SCANCODE_TAB: nav(e.key.keysym.mod & KMOD_SHIFT ? NPrev : NNext); break;
        default: break;
        }
        return true;
    case SDL_MOUSEMOTION:
        if (SDL_GetTicks() < g_still_until) return true;
        if (const Hit* h = hit(e.motion.x, e.motion.y); h && h->item >= 0) {
            g_sel = h->item;
            if (g_tab == TabKeys) g_slot = std::max(0, h->slot);
        }
        return true;
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button != SDL_BUTTON_LEFT) return true;
        if (const Hit* h = hit(e.button.x, e.button.y)) {
            if (h->tab >= 0) { g_tab = h->tab; g_sel = g_scroll = 0; }
            else {
                auto v = items();
                if (h->item >= (int)v.size()) return true;
                g_sel = h->item;
                if (v[g_sel].kind == 0) change(v[g_sel], h->slot < 0 ? -1 : 1);
                else { if (v[g_sel].kind == 2) g_slot = h->slot; activate(v[g_sel]); }
            }
        }
        return true;
    case SDL_MOUSEWHEEL:
        nav(e.wheel.y > 0 ? NUp : NDown);
        return true;
    case SDL_CONTROLLERBUTTONDOWN:
        switch (e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: nav(NUp); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: nav(NDown); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: nav(NLeft); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: nav(NRight); break;
        case SDL_CONTROLLER_BUTTON_A: nav(NOk); break;
        case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_START: nav(NBack); break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: nav(NPrev); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: nav(NNext); break;
        }
        return true;
    }
    return false;
}

static float axis_f(SDL_GameController* c, SDL_GameControllerAxis a) { return c ? SDL_GameControllerGetAxis(c, a) / 32767.0f : 0.0f; }

void apply_pad(PadState& p, SDL_GameController* ctrl) {
    const bool focus = g_win && (SDL_GetWindowFlags(g_win) & SDL_WINDOW_INPUT_FOCUS);
    // The mouse is the camera's while there is one to turn.
    const bool flying = host_ui::free_on();
    gx::render_set_scene_only(host_ui::g_app || (flying && !V.free_hud), flying && !V.free_fog);
    const bool want = focus && !g_open && (flying || (V.mouse_cam && host_ui::camera_live()));
    if (want != g_captured) {
        g_captured = want;
        SDL_SetRelativeMouseMode(want ? SDL_TRUE : SDL_FALSE);
    }
    // The menu, by the left stick: a step per push, repeating while held.
    if (g_open) {
        static Uint32 next;
        static int held = -1;
        const float x = axis_f(ctrl, SDL_CONTROLLER_AXIS_LEFTX), y = axis_f(ctrl, SDL_CONTROLLER_AXIS_LEFTY);
        const int dir = y < -0.6f ? NUp : y > 0.6f ? NDown : x < -0.6f ? NLeft : x > 0.6f ? NRight : -1;
        const Uint32 now = SDL_GetTicks();
        if (dir < 0) held = -1;
        else if (dir != held || now >= next) { next = now + (dir != held ? 400 : 110); held = dir; if (g_binding < 0) nav((Nav)dir); }
        return;
    }
    if (host_ui::g_app) { p = PadState{}; p.connected = true; return; }
    const uint8_t* k = SDL_GetKeyboardState(nullptr);
    const Uint32 mb = focus && SDL_GetTicks() - g_focus_at > 250 ? SDL_GetMouseState(nullptr, nullptr) : 0;
    auto key = [&](int b) { return b <= 0 ? false : b >= kMouse ? (mb & SDL_BUTTON(b - kMouse)) != 0 : k[b] != 0; };
    bool on[kActions];
    bool any = false;
    const bool alt = k[SDL_SCANCODE_LALT] || k[SDL_SCANCODE_RALT];   // alt+enter is the window's
    for (int i = 0; i < kActions; i++) {
        on[i] = !(alt && i == BStart) && (key(B.key[i][0]) || key(B.key[i][1]));
        const int c = B.pad[i];
        if (ctrl && c >= kAxis) {
            const int t = SDL_GameControllerGetAxis(ctrl, (SDL_GameControllerAxis)(c - kAxis));
            if (i == BL) p.trig_l = std::max(p.trig_l, (uint8_t)(t * 255 / 32767));
            if (i == BR) p.trig_r = std::max(p.trig_r, (uint8_t)(t * 255 / 32767));
            on[i] |= t > (i == BL || i == BR ? 30000 : 16000);
        } else if (ctrl && c >= kPad) on[i] |= SDL_GameControllerGetButton(ctrl, (SDL_GameControllerButton)(c - kPad)) != 0;
        any |= on[i];
    }
    static bool free_was;
    if (on[Free] && !free_was && (flying || !g_wait_release)) toggle_free();
    free_was = on[Free];
    static Uint64 fly_at;
    const Uint64 fly_now = SDL_GetPerformanceCounter();
    const float dt = std::min(0.1f, (float)(fly_now - fly_at) / SDL_GetPerformanceFrequency());
    fly_at = fly_now;
    if (host_ui::free_on()) {
        // All of the controls are the camera's; the game sees a pad at rest.
        auto dead = [](float v) { return fabsf(v) > 0.15f ? v : 0.0f; };
        const float lx = dead(axis_f(ctrl, SDL_CONTROLLER_AXIS_LEFTX)), ly = -dead(axis_f(ctrl, SDL_CONTROLLER_AXIS_LEFTY));
        const float rx = dead(axis_f(ctrl, SDL_CONTROLLER_AXIS_RIGHTX)), ry = dead(axis_f(ctrl, SDL_CONTROLLER_AXIS_RIGHTY));
        const float lift = dead(axis_f(ctrl, SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) - dead(axis_f(ctrl, SDL_CONTROLLER_AXIS_TRIGGERLEFT));
        const bool fast = k[SDL_SCANCODE_LSHIFT] || (ctrl && SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
        const float w = host_ui::free_wheel();
        if (w != 0.0f) V.free_speed = (int)std::clamp(V.free_speed * powf(1.25f, w), 500.0f, 400000.0f);
        const float step = V.free_speed * dt * (fast ? 4.0f : 1.0f);
        host_ui::free_move((std::clamp((float)on[SRight] - (float)on[SLeft] + lx, -1.0f, 1.0f)) * step,
                           (std::clamp((float)(k[SDL_SCANCODE_E] || k[SDL_SCANCODE_SPACE]) - (float)(k[SDL_SCANCODE_Q] || k[SDL_SCANCODE_LCTRL]) + lift, -1.0f, 1.0f)) * step,
                           (std::clamp((float)on[SUp] - (float)on[SDown] + ly, -1.0f, 1.0f)) * step);
        if (rx != 0.0f || ry != 0.0f)
            host_ui::add_mouse(rx * 2.6f * dt * (V.invert_x ? -1 : 1), ry * 1.8f * dt * (V.invert_y ? -1 : 1), 0);
        p = PadState{};
        p.connected = true;
        g_wait_release = true;
        return;
    }
    if (g_wait_release) {
        if (any) { p = PadState{}; p.connected = true; return; }
        g_wait_release = false;
    }
    for (int i = 0; i < kActions; i++) if (on[i]) p.buttons |= kPadBit[i];
    if (on[BL] && B.pad[BL] < kAxis) p.trig_l = 255;
    if (on[BR] && B.pad[BR] < kAxis) p.trig_r = 255;
    if (key(B.key[BL][0]) || key(B.key[BL][1])) p.trig_l = 255;
    if (key(B.key[BR][0]) || key(B.key[BR][1])) p.trig_r = 255;
    auto stick = [&](int r, int l, int u, int d, SDL_GameControllerAxis ax, SDL_GameControllerAxis ay, uint8_t& ox, uint8_t& oy) {
        float x = (float)on[r] - (float)on[l], y = (float)on[u] - (float)on[d];
        const float cx = axis_f(ctrl, ax), cy = -axis_f(ctrl, ay);
        if (fabsf(cx) > 0.12f || fabsf(cy) > 0.12f) { x = cx; y = cy; }
        else if (x != 0 && y != 0) { x *= 0.75f; y *= 0.75f; }   // the console's stick gate
        if (x == 0 && y == 0) return;
        ox = (uint8_t)std::clamp(128 + (int)(x * 100), 0, 255);
        oy = (uint8_t)std::clamp(128 + (int)(y * 100), 0, 255);
    };
    stick(SRight, SLeft, SUp, SDown, SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, p.stick_x, p.stick_y);
    stick(CRight, CLeft, CUp, CDown, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY, p.cstick_x, p.cstick_y);
}

// Our row in the game's Options menu: below its last one. Moving onto it is taken from the
// game, moving off it is given back; see host_ui.h. After scripted input, so tests reach it.
void options_row(PadState& p) {
    static bool was_u, was_d, was_a, was_b, swallow;
    const bool u = (p.buttons & PAD_UP) || p.stick_y > 190, d = (p.buttons & PAD_DOWN) || p.stick_y < 66;
    const bool a = p.buttons & (PAD_A | PAD_START), b = p.buttons & PAD_B;
    const bool eu = u && !was_u, ed = d && !was_d, ea = a && !was_a, eb = b && !was_b;
    was_u = u; was_d = d; was_a = a; was_b = b;
    if (g_open) return;
    const host_ui::Options o = host_ui::options_state();
    if (!o.open || !host_ui::g_row.label) { swallow = false; return; }
    if (swallow && !u && !d && !a) swallow = false;
    if (!o.focus) {
        if ((ed && o.cursor == o.last) || (eu && o.cursor == 0)) { host_ui::options_set_focus(true); swallow = true; }
    } else if (ea) { set_open(true); swallow = true; }
    else if (eb) host_ui::options_set_focus(false);
    else if (eu || ed) {
        host_ui::options_set_focus(false);
        // From the bottom, up is the last row and down the first; the game's cursor is on one
        // of the two, and wraps to the other when it is given the push.
        swallow = eu ? o.cursor == o.last : o.cursor == 0;
    } else swallow = true;
    if (swallow) { p = PadState{}; p.connected = true; }
}
}  // namespace settings

const app_ui::App* app_ui::g_ui;
namespace app_ui {
using settings::Vtx;
void box(Rect r, uint32_t l, uint32_t rr) { settings::box({r.x, r.y, r.w, r.h}, l, rr); }
void quad(const float p[8], uint32_t c) {
    const uint32_t k = settings::rgba(c);
    for (int i : {0, 1, 2, 2, 1, 3}) settings::g_vtx.push_back({p[i * 2], p[i * 2 + 1], -1, -1, k});
}
void line(float x0, float y0, float x1, float y1, float w, uint32_t c) {
    const float dx = x1 - x0, dy = y1 - y0, l = std::max(1e-3f, hypotf(dx, dy)), nx = -dy / l * w / 2, ny = dx / l * w / 2;
    const float p[8] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x0 - nx, y0 - ny, x1 - nx, y1 - ny};
    quad(p, c);
}
void text(const std::string& s, float x, float y, float h, uint32_t c) { settings::text(s, x, y, h, c); }
float text_width(const std::string& s, float h) { return settings::text_width(s, h); }
void image(Rect r, float u0, float v0, float u1, float v1, uint32_t t) { settings::quad({r.x, r.y, r.w, r.h}, u0 + 2, v0 + 2, u1 + 2, v1 + 2, t, t); }
void set_art(int w, int h, const uint32_t* px) {
    if (!settings::g_art) glGenTextures(1, &settings::g_art);
    GLint was = 0;
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
    glBindTexture(GL_TEXTURE_2D, settings::g_art);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, (GLuint)was);
}
Rect picture(bool* wide) {
    *wide = settings::V.wide;
    const float a = settings::V.wide ? 16.0f / 9 : 4.0f / 3;
    float h = (float)settings::g_h, w = h * a;
    if (w > settings::g_w) { w = (float)settings::g_w; h = w / a; }
    return {(settings::g_w - w) / 2, (settings::g_h - h) / 2, w, h};
}
bool settings_open() { return settings::g_open; }
void open_settings() { settings::g_tab = settings::g_sel = 0; settings::set_open(true); }
void quit() { settings::save(); host_ui::g_hold = false; settings::g_quit = true; }
}  // namespace app_ui
