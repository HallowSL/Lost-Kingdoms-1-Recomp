// Entry point and SDL frontend: window, input, audio. The main thread executes GX
// batches produced by the guest thread.
#include "runtime.h"
#include "platform.h"
#include "input_script.h"
#include "input_log.h"
#include "input_map.h"
#include "gx/render_gl.h"
#include "gx/gl.h"
#include "hw/pad.h"
#include "vr_game.h"
#include "telemetry.h"
#include "record.h"
#ifdef GCN_OPENXR
#include "xr_desktop.h"
#endif
#ifdef _WIN32
// Console app: keep our own main() rather than SDL2main's WinMain shim.
#define SDL_MAIN_HANDLED
#endif
#include <SDL.h>
#include "settings.h"
#include "host_ui.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

uint32_t boot_load(const char* iso_path);
#ifdef GCN_PICK_DISC
// Of the app's own: its folder and log settled, a last word shown, and the player's disc found.
void app_settle(int argc, char** argv);
void app_alert(const char* text);
std::string app_disc(const char* given, bool may_ask);
#endif
void debug_dump_threads();
void debug_sampler_start();
bool write_png(const char* path, const uint8_t* rgba, int w, int h);

// ---------------------------------------------------------------------------
// --eye renders through the stereo path into an offscreen target and shows that in the
// window instead of the flat frame: the eye sits where the game's camera is, looking
// straight ahead with a 90 degree field, so a VR change can be looked at here before it
// goes anywhere near a headset. --first-person puts the eye wherever the game project's
// eye hook says (render_set_first_person), on the player's vehicle for a racing game.
// --dump-dir/--dump-every write the eye's frames as PNGs.
// ---------------------------------------------------------------------------
static bool g_eye_mode = false;
static GLuint g_eye_fbo, g_eye_tex, g_eye_depth;
static const int kEyeW = 960, kEyeH = 720;
// The game's VR settings (eye_init), for the eye's planes and the HUD frame's placement.
static VrConfig g_eye_cfg;

static void eye_init() {
    glGenTextures(1, &g_eye_tex);
    glBindTexture(GL_TEXTURE_2D, g_eye_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kEyeW, kEyeH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenRenderbuffers(1, &g_eye_depth);
    glBindRenderbuffer(GL_RENDERBUFFER, g_eye_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, kEyeW, kEyeH);
    glGenFramebuffers(1, &g_eye_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, g_eye_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_eye_tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, g_eye_depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fatal("eye fbo incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // The game's VR settings as a headset would have them -- its defaults, then ./vr.txt --
    // so the preview shows what the game's hooks do: its world pitch, its depth layers and
    // what its eye filter leaves out.
    const VrConfig& c = g_eye_cfg = vr::load_config(".");
    gx::render_set_world_pitch(c.world_pitch_deg * 3.14159265f / 180.0f);
    gx::render_set_depth_layers(c.background_band, c.foreground_band, c.foreground_scale, c.hud_band, c.hud_band_scale);
    gx::render_set_hud_push(c.hud_push_below, c.hud_push_to);
    gx::render_set_view_space_world(c.view_space_world);
    gx::render_set_eye_filter(vr::game_hooks().eye_filter);
    gx::render_set_vr_morph(1.0f, nullptr);
}

// Column-major, as glUniformMatrix4fv takes them. The view is the identity: the eye is
// wherever the renderer's world transform puts it.
static void eye_matrices(float* proj, float* view, float* hud) {
    const float fov = 1.0f;   // tan(45 deg): a 90 degree vertical field
    const float aspect = (float)kEyeW / (float)kEyeH;
    const float u = g_eye_cfg.units_per_metre;
    const float n = g_eye_cfg.near_m * u, f = g_eye_cfg.far_m * u;
    memset(proj, 0, 16 * sizeof(float));
    proj[0] = 1.0f / (fov * aspect);
    proj[5] = 1.0f / fov;
    proj[10] = -(f + n) / (f - n);
    proj[11] = -1.0f;
    proj[14] = -(2.0f * f * n) / (f - n);
    memset(view, 0, 16 * sizeof(float));
    view[0] = view[5] = view[10] = view[15] = 1.0f;
    gx::render_hud_frame(g_eye_cfg.hud_distance_m * u, fov, g_eye_cfg.hud_scale, g_eye_cfg.hud_height_m * u,
                         g_eye_cfg.hud_pitch_deg * 3.14159265f / 180.0f, hud);
}

static void eye_dump(uint32_t n) {
    std::vector<uint8_t> px((size_t)kEyeW * kEyeH * 4), fl(px.size());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_eye_fbo);
    glReadPixels(0, 0, kEyeW, kEyeH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    const size_t stride = (size_t)kEyeW * 4;
    for (int y = 0; y < kEyeH; y++) memcpy(&fl[y * stride], &px[(size_t)(kEyeH - 1 - y) * stride], stride);
    for (size_t i = 3; i < fl.size(); i += 4) fl[i] = 255;
    char path[512];
    snprintf(path, sizeof(path), "%s/eye_%05u.png", gx::g_dump_dir, n);
    write_png(path, fl.data(), kEyeW, kEyeH);
}

// Stringify, to quote the required GL version in a message without a format argument.
#define GCN_STR_(x) #x
#define GCN_STR(x) GCN_STR_(x)

bool save_window_png(const char* path, int w, int h) {
    std::vector<uint8_t> px((size_t)w * h * 4), up(px.size());
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (int y = 0; y < h; y++) memcpy(&up[(size_t)y * w * 4], &px[(size_t)(h - 1 - y) * w * 4], (size_t)w * 4);
    for (size_t i = 3; i < up.size(); i += 4) up[i] = 255;
    return write_png(path, up.data(), w, h);
}

#ifdef GCN_EDGEPROF
extern "C" { extern EdgeSite __start_edgesites[], __stop_edgesites[]; }
static void edge_dump() {
    std::vector<EdgeSite*> v;
    uint64_t t = 0;
    for (EdgeSite* e = __start_edgesites; e < __stop_edgesites; e++) if (e->n) { v.push_back(e); t += e->n; }
    std::sort(v.begin(), v.end(), [](EdgeSite* a, EdgeSite* b) { return a->n > b->n; });
    for (size_t i = 0; i < v.size() && i < 40; i++) fprintf(stderr, "EDGE %5.1f%% %s:%llu\n", v[i]->n * 100.0 / t, v[i]->fn, (unsigned long long)v[i]->line);
}
#endif
// saves/perf.txt: a line a second on how the frames went, so that a slow spell on another
// machine can be told apart afterwards -- the game, the renderer, the GPU or the display.
namespace perf {
static FILE* f;
static GLuint q[4];
static bool pending[4];
static int slot;
static std::chrono::steady_clock::time_point t_start, t_begin, t_drawn, t_sec, t_last;
static int frames, slow;
static double draw_max, draw_sum, swap_sum, gap_max, gpu_max, gpu_sum;
static int gpu_n;
static double ms(std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }
static void begin() {
    t_begin = std::chrono::steady_clock::now();
    if (!f) {
        f = fopen("saves/perf.txt", "w");
        if (!f) return;
        t_start = t_sec = t_last = t_begin;
        fprintf(f, "%s | %s\ntime frames slow | longest gap | draw avg max | gpu avg max | swap avg | scale window (ms)\n",
                (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));
        glGenQueries(4, q);
    }
    slot = (slot + 1) & 3;
    if (pending[slot]) {
        GLint done = 0;
        glGetQueryObjectiv(q[slot], GL_QUERY_RESULT_AVAILABLE, &done);
        if (done) {
            GLuint64 ns = 0;
            glGetQueryObjectui64v(q[slot], GL_QUERY_RESULT, &ns);
            gpu_sum += ns / 1e6; gpu_max = std::max(gpu_max, ns / 1e6); gpu_n++;
        }
    }
    glBeginQuery(GL_TIME_ELAPSED, q[slot]);
    pending[slot] = true;
}
static void drawn() {
    if (!f) return;
    glEndQuery(GL_TIME_ELAPSED);
    t_drawn = std::chrono::steady_clock::now();
    draw_sum += ms(t_begin, t_drawn); draw_max = std::max(draw_max, ms(t_begin, t_drawn));
}
static void shown(int scale, int w, int h) {
    if (!f) return;
    const auto now = std::chrono::steady_clock::now();
    swap_sum += ms(t_drawn, now);
    const double gap = ms(t_last, now);
    t_last = now;
    gap_max = std::max(gap_max, gap);
    slow += gap > 25.0;
    frames++;
    if (ms(t_sec, now) < 1000.0) return;
    fprintf(f, "%6.1f %3d %2d | %6.1f | %5.1f %6.1f | %5.1f %6.1f | %5.1f | %dx %dx%d\n", ms(t_start, now) / 1000.0, frames, slow, gap_max,
            draw_sum / frames, draw_max, gpu_n ? gpu_sum / gpu_n : 0.0, gpu_max, swap_sum / frames, scale, w, h);
    fflush(f);
    t_sec = now;
    frames = slow = gpu_n = 0;
    draw_max = draw_sum = swap_sum = gap_max = gpu_max = gpu_sum = 0;
}
}  // namespace perf

static void on_interrupt() {
#ifdef GCN_EDGEPROF
    edge_dump();
#endif
    // GCN_RAM_DUMP=<path>: the guest RAM at the interrupt, for reading the game's state offline.
    if (const char* path = getenv("GCN_RAM_DUMP")) {
        FILE* f = fopen(path, "wb");
        if (!f) perror("GCN_RAM_DUMP");
        else { fwrite(g_mem, 1, RAM_SIZE, f); fclose(f); fprintf(stderr, "RAM written to %s\n", path); }
    }
    plat_watchdog(2, 2);  // never hang in here (stdio locks may be held by other threads)
    input_log_end();
    input_map_shutdown();  // a wheel left pushing is a wheel pushing at nobody
    debug_dump_threads();
    plat_exit_now(1);
}

static void on_fault(const void* fault_addr, int code) {
    if (const char* path = getenv("GCN_RAM_DUMP")) {
        if (FILE* f = fopen(path, "wb")) { fwrite(g_mem, 1, RAM_SIZE, f); fclose(f); fprintf(stderr, "RAM written to %s\n", path); }
    }
    uintptr_t a = (uintptr_t)fault_addr;
    if (a >= (uintptr_t)g_mem && a < (uintptr_t)g_mem + 0x40000000)
        fprintf(stderr, "\nFAULT: guest memory access at (addr & 0x3FFFFFFF) = %08lX\n", (unsigned long)(a - (uintptr_t)g_mem));
    else
        fprintf(stderr, "\nFAULT: host address %p (code %d)\n", fault_addr, code);
    plat_watchdog(g_fatal_alert ? 600 : 2, 2);
    input_log_end();
    input_map_shutdown();
    plat_backtrace_print();
    debug_dump_threads();
    fflush(stderr);
    if (g_fatal_alert) g_fatal_alert("The game stopped unexpectedly.");
    plat_exit_now(1);
}

bool audio_open();

// ---------------------------------------------------------------------------
// Input: keyboard + first game controller -> GC pad 1, and controls.txt (input_map.h)
// ---------------------------------------------------------------------------
static SDL_GameController* g_ctrl;

// The bound keys, mouse and first game controller (settings.h), and controls.txt, merged
// into `p`: buttons are added, and a stick or trigger is taken over only while it is pushed,
// so that they can share the pad with a headset's controllers (xr_desktop.cpp).
static void merge_desktop_pad(PadState& p) {
    settings::apply_pad(p, g_ctrl);
    input_map_apply(p);
    // The pad's rumble motor on the gamepad, renewed while it runs.
    static bool rumbling = false;
    const bool motor = pad_motor(0);
    if (g_ctrl && (motor || rumbling)) SDL_GameControllerRumble(g_ctrl, motor ? 0x6000 : 0, motor ? 0xA000 : 0, motor ? 200 : 0);
    rumbling = motor;
}

static void update_pad() {
    PadState p;
    p.connected = true;
    merge_desktop_pad(p);
    input_script_apply(p);
    settings::options_row(p);
    if (settings::menu_open()) { p = PadState{}; p.connected = true; }
    pad_set_state(0, p);
}

// The window's events. False once the user has asked to quit.
static bool pump_events() {
    SDL_Event e;
    bool running = true;
    while (SDL_PollEvent(&e)) {
        input_map_event(e);
        if (settings::event(e)) continue;
        if (e.type == SDL_QUIT) running = false;
        // A device controls.txt binds is the file's alone.
        else if (e.type == SDL_CONTROLLERDEVICEADDED && !g_ctrl && !input_map_binds_index(e.cdevice.which))
            g_ctrl = SDL_GameControllerOpen(e.cdevice.which);
        else if (e.type == SDL_CONTROLLERDEVICEREMOVED && g_ctrl && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_ctrl)) == e.cdevice.which) {
            SDL_GameControllerClose(g_ctrl);
            g_ctrl = nullptr;
        }
    }
    return running && !settings::quit_requested();
}

// An extracted disc of this build's game in, beside or above the working directory: the
// right disc ID, and a main.dol of the size this was recompiled from (another revision of
// the same game carries the same ID).
static std::string find_extracted_disc() {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto matches = [](const fs::path& d) {
        std::error_code e;
        char id[6] = {};
        FILE* f = fopen((d / "sys" / "boot.bin").string().c_str(), "rb");
        if (!f) return false;
        const bool got = fread(id, 1, 6, f) == 6;
        fclose(f);
        return got && !memcmp(id, GCN_DISC_ID, 6) && fs::file_size(d / "sys" / "main.dol", e) == GCN_DOL_SIZE && !e;
    };
    fs::path dir = fs::current_path(ec);
    for (int up = 0; up < 3 && !dir.empty(); up++, dir = dir.parent_path()) {
        if (matches(dir)) return dir.string();
        fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec))
            if (matches(it->path())) return it->path().string();
    }
    return {};
}

// ---------------------------------------------------------------------------
int main(int argc, char** argv) {
    // The game resetting the console starts it again in a fresh process, as a power cycle
    // would -- except in a replay, which would only replay itself from the start again.
#ifdef GCN_PICK_DISC
    app_settle(argc, argv);
#endif
    static char** s_argv = argv;
    set_reset_handler([](uint32_t, uint32_t) {
        if (input_replay_active()) return;
        plat_relaunch(s_argv);
    });
    // Default: the image the build was configured with, else the first image in ./rom
#ifdef GCN_PICK_DISC
    std::string iso_default;
#else
    std::string iso_default = GCN_DEFAULT_ISO;
    if (!plat_readable(iso_default.c_str())) iso_default = plat_find_file("rom", ".iso");
    if (iso_default.empty()) iso_default = plat_find_file("rom", ".ciso");
    if (iso_default.empty()) iso_default = find_extracted_disc();
#endif
    const char* iso = iso_default.c_str();
    bool headless = false, hidden = false, input_log = true, first_person = false, fast = false, vr = false;
    std::string input_log_dir, replay_dir;
    // --record=<file>[ --record-size=WxH]: a movie of the window with the game's audio (record.h).
    const char* record_to = nullptr;
    int record_w = 2560, record_h = 1440;
    const char* controls = "controls.txt";
    bool test_ffb = false;
    // --telemetry[=host:port]: the game's motion to a motion platform (telemetry.h).
    const char* telemetry_to = getenv("GCN_TELEMETRY");
    int scale = 0;   // 0: the settings'
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--log-all")) for (auto& e : g_log_enabled) e = true;
        else if (!strncmp(argv[i], "--log=", 6)) {
            if (!log_enable_list(argv[i] + 6)) { fprintf(stderr, "--log: unknown category in %s (cpu,os,hw,dvd,gx,vi,si,exi,dsp,ai,thr)\n", argv[i] + 6); return 1; }
        }
        else if (!strcmp(argv[i], "--eye")) g_eye_mode = true;
        else if (!strcmp(argv[i], "--vr")) vr = true;
        else if (!strcmp(argv[i], "--list-controls")) return input_map_probe();
        else if (!strcmp(argv[i], "--test-ffb")) test_ffb = true;
        else if (!strncmp(argv[i], "--controls=", 11)) controls = argv[i] + 11;
        else if (!strcmp(argv[i], "--telemetry")) telemetry_to = "";
        else if (!strncmp(argv[i], "--telemetry=", 12)) telemetry_to = argv[i] + 12;
        else if (!strcmp(argv[i], "--first-person")) first_person = true;
        else if (!strcmp(argv[i], "--no-input-log")) input_log = false;
        else if (!strncmp(argv[i], "--input-log=", 12)) input_log_dir = argv[i] + 12;
        else if (!strncmp(argv[i], "--replay=", 9)) replay_dir = argv[i] + 9;
        else if (!strcmp(argv[i], "--sample")) debug_sampler_start();
        else if (!strcmp(argv[i], "--no-music")) { void audio_mute_music(bool); audio_mute_music(true); }
        else if (!strncmp(argv[i], "--record=", 9)) record_to = argv[i] + 9;
        else if (!strncmp(argv[i], "--record-size=", 14)) sscanf(argv[i] + 14, "%dx%d", &record_w, &record_h);
        else if (!strcmp(argv[i], "--headless")) headless = true;
        else if (!strcmp(argv[i], "--hidden")) hidden = true;
        else if (!strcmp(argv[i], "--fast")) fast = true;
        else if (!strcmp(argv[i], "--cull-swap")) gx::g_cull_swap = true;
        else if (!strncmp(argv[i], "--scale=", 8)) scale = atoi(argv[i] + 8);
        else if (!strncmp(argv[i], "--dump-dir=", 11)) gx::g_dump_dir = argv[i] + 11;
        else if (!strncmp(argv[i], "--dump-every=", 13)) gx::g_dump_every = atoi(argv[i] + 13);
        else if (argv[i][0] != '-') iso = argv[i];
    }
    if (test_ffb) return input_map_test_ffb(controls);
    plat_install_crash_handlers(on_interrupt, on_fault);
    if (record_to && !record::start(record_to, record_w, record_h, 60)) return 1;
    if (telemetry_to && !telemetry::configure(telemetry_to)) {
        fprintf(stderr, "--telemetry: could not set up the telemetry socket\n");
        return 1;
    }
#ifndef GCN_OPENXR
    if (vr) {
        fprintf(stderr, "--vr: this build has no OpenXR frontend (GCN_OPENXR is off, or this platform has none).\n");
        return 1;
    }
#endif

#ifdef GCN_PICK_DISC
    input_log = input_log && !input_log_dir.empty();   // a recording only when asked for one
    iso_default = app_disc(iso, !headless);
    if (iso_default.empty()) return 1;
    iso = iso_default.c_str();
    if (!headless) g_fatal_alert = app_alert;
#endif
    if (!plat_readable(iso)) {
        fprintf(stderr, "No game image found. Put your " GCN_GAME_TITLE " .iso or .ciso in rom/ or pass its path.\n");
        return 1;
    }
    mem_init();
    timing_init();
    if (fast) clock_set_scale(0);  // run as fast as the host allows; the game sees 60 Hz regardless
    input_script_init();

    // Every run records what the guest read from the controller, so that a route to
    // wherever something went wrong can be played back with --replay=<dir>. See
    // input_log.h. --no-input-log turns it off; --input-log=<dir> names the directory.
    // The memory card is snapshotted into the log, and a replay runs on a scratch copy
    // of that snapshot rather than the real card.
    std::string replay_card;
    if (!replay_dir.empty()) {
        if (!input_replay_load(replay_dir, replay_card)) return 1;
        if (!replay_card.empty()) g_memcard_path = replay_card.c_str();
    }
    if (input_log) {
        if (input_log_dir.empty()) {
            char stamp[64];
            time_t now = time(nullptr);
            strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", localtime(&now));
            input_log_dir = std::string("saves/inputs/") + stamp;
        }
        input_log_start(input_log_dir, replay_card.empty() ? "saves/memcard_a.raw" : replay_card);
    }

    if (headless) {
        uint32_t entry = boot_load(iso);
        threads_start_boot(entry);
        for (;;) {
            PadState p;
            p.connected = true;
            input_script_apply(p);
            pad_set_state(0, p);
            auto b = gx::take_batch(5);  // discard
            (void)b;
        }
    }

#ifdef _WIN32
    SDL_SetMainReady();
#endif
    // Joysticks are read without the window's focus: in --vr the headset has it, and a
    // wheel or pedals have no reason to stop when another window is clicked.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_HAPTIC) != 0) fatal("SDL_Init: %s", SDL_GetError());
    input_map_load(controls);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    const bool gl_debug = getenv("GCN_GL_DEBUG") != nullptr;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG |
                                                  (gl_debug ? SDL_GL_CONTEXT_DEBUG_FLAG : 0));
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    if (host_ui::g_early) host_ui::g_early();
    settings::load("saves/settings.ini");
    int win_w = 1280, win_h = 960;
    settings::window_size(&win_w, &win_h);
    SDL_Window* win = SDL_CreateWindow(GCN_APP_LABEL, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       win_w, win_h, (hidden ? 0 : settings::window_flags()) | SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                       (hidden ? SDL_WINDOW_HIDDEN : 0));
    if (!win) fatal("SDL_CreateWindow: %s", SDL_GetError());
    // Ask for the newest core profile first: the renderer needs only GCN_GL_MAJOR.MINOR, but an
    // OpenXR runtime may want more of the context it shares (Meta's wants 4.0), and drivers
    // hand back exactly the version asked for.
    SDL_GLContext ctx = nullptr;
    static const int kTry[][2] = {{4, 6}, {4, 5}, {4, 3}, {4, 1}, {4, 0}};
    for (const auto& v : kTry) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, v[0]);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, v[1]);
        if ((ctx = SDL_GL_CreateContext(win))) break;
    }
    if (!ctx) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, GCN_GL_MAJOR);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, GCN_GL_MINOR);
        ctx = SDL_GL_CreateContext(win);
    }
    static const char* kGLHelp =
        "  The renderer needs an OpenGL " GCN_STR(GCN_GL_MAJOR) "." GCN_STR(GCN_GL_MINOR)
        " core profile. If this host only\n"
        "  offers legacy OpenGL (\"GDI Generic\" 1.1, typical for a VM with no GL driver),\n"
        "  install a GL implementation that provides it -- see docs/dev/graphics.md.";
    if (!ctx) fatal("SDL_GL_CreateContext: %s\n%s", SDL_GetError(), kGLHelp);
    SDL_GL_SetSwapInterval(0);
    // A legacy driver still "loads": it resolves the GL 1.1 exports and leaves every
    // 2.0+ entry point null, so check the version before handing off to the renderer.
    int glver = gl_load_with(SDL_GL_GetProcAddress);
    if (glver < GCN_GL_VERSION_MIN) {
        fatal("OpenGL %d.%d is too old (got \"%s\" / \"%s\")\n%s",
              glver / 10, glver % 10, glGetString(GL_VERSION) ? (const char*)glGetString(GL_VERSION) : "?",
              glGetString(GL_RENDERER) ? (const char*)glGetString(GL_RENDERER) : "?", kGLHelp);
    }
    LOG(LOG_GX, "GL: %s / %s", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    if (gl_debug) gl_debug_enable(SDL_GL_GetProcAddress);
    // Beside the memory card: both are state this machine accumulates for this game.
    plat_make_dirs("saves");
    gx::render_set_shader_cache("saves/shaders.bin");
#ifdef GCN_OPENXR
    // --vr: the headset takes over from here, the window staying up as a mirror.
    if (vr) {
        const int rc = xr_desktop_main({win, pump_events, merge_desktop_pad}, iso);
        record::finish();
        input_log_end();
        input_map_shutdown();
        threads_request_quit();
        plat_exit_now(rc);
    }
#endif
    gx::render_init(scale ? scale : settings::initial_scale(2));
    settings::attach(win);
    gx::render_set_late_turn([] {
        gx::LateTurn t{0, 0, host_ui::g_pitch_lo, host_ui::g_pitch_hi};
        host_ui::mouse_total(&t.yaw, &t.pitch);
        if (host_ui::free_on()) { t.pitch_lo = -host_ui::kFreePitch; t.pitch_hi = host_ui::kFreePitch; }
        return t;
    });
    if (g_eye_mode) eye_init();
    if (first_person) gx::render_set_first_person(true);
    if (gx::g_dump_dir) plat_make_dirs(gx::g_dump_dir);

    audio_open();

    uint32_t entry = boot_load(iso);
    threads_start_boot(entry);

    bool running = true;
    uint32_t frames = 0;
    const float theater_stereo_m = getenv("GCN_THEATER_STEREO") ? (float)atof(getenv("GCN_THEATER_STEREO")) : 0.0f;
    auto t0 = std::chrono::steady_clock::now();
    while (running) {
        running = pump_events();
        update_pad();
        int dw, dh;
        SDL_GL_GetDrawableSize(win, &dw, &dh);
        gx::render_set_window_size(dw, dh);
        if (!g_eye_mode) settings::frame_target(win);
        auto b = gx::take_batch(4);
        if (!b) {
            // Nothing drawn: a movie may be decoding straight into the framebuffer.
            static RamFrame ram;
            if (!vi_take_ram_frame(ram)) {
                if (settings::wants_redraw()) { settings::finish_frame(win); SDL_GL_SwapWindow(win); }
                continue;
            }
            gx::render_present_ram(ram);
            settings::finish_frame(win);
            SDL_GL_SwapWindow(win);
            frames++;
            continue;
        }
        // The second showing of a picture is due half a game's frame after the first, whenever
        // the game sent it; the hand is read again at the last moment either way.
        static uint64_t first_at;
        if (gx::render_smooth_second(*b)) {
            while (running && !settings::menu_open() && host_ns() < first_at + 16683000ull) {
                plat_sleep_ns(std::min<uint64_t>(1000000, first_at + 16683000ull - host_ns() + 1));
                running = pump_events();
                update_pad();
            }
        } else {
            running = pump_events();
            first_at = host_ns();
        }
        // GCN_STEREOLOG=1: what the game's stereo hook (vr_game.h) would have a headset
        // show, whenever the answer changes, numbered as the frame dumps are.
        static const bool stereolog = getenv("GCN_STEREOLOG") != nullptr;
        if (stereolog && vr::game_hooks().wants_stereo) {
            static int last = -1;
            const int want = vr::game_hooks().wants_stereo(*b) ? 1 : 0;
            if (want != last) {
                last = want;
                fprintf(stderr, "[stereo] frame %u: %s\n", gx::present_count(), want ? "stereo" : "theater");
            }
        }
        perf::begin();
        bool presented;
        if (g_eye_mode) {
            float P[16], V[16], H[16];
            eye_matrices(P, V, H);
            gx::render_set_vr_eye(P, V, H);
            presented = gx::render_execute_eye(*b, g_eye_fbo, kEyeW, kEyeH, true);
            static uint32_t eye_frames = 0;
            eye_frames++;
            if (gx::g_dump_dir && gx::g_dump_every && eye_frames % gx::g_dump_every == 0) eye_dump(eye_frames);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, g_eye_fbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glBlitFramebuffer(0, 0, kEyeW, kEyeH, 0, 0, dw, dh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        } else if (theater_stereo_m > 0.0f &&
                   (!vr::game_hooks().wants_panel_pair || vr::game_hooks().wants_panel_pair(*b))) {
            // GCN_THEATER_STEREO=<metres>: the flat frame as the stereo pair a headset
            // would hang on its panel, the eyes that far apart; the window shows the right
            // eye's, and the frame dumps come in pairs (_l, _r). The panel is the headset
            // frontend's, 3.2 m wide (kQuadW there), in the game's units. A frame the game
            // wants flat (wants_panel_pair) is drawn flat, as the headset does.
            static const float u = [] {
                VrConfig d;
                if (vr::game_hooks().config_defaults) vr::game_hooks().config_defaults(d);
                gx::render_set_panel_band(d.panel_band);
                return d.units_per_metre;
            }();
            presented = gx::render_execute_stereo_pair(*b, 0, 0, theater_stereo_m * u, 3.2f * u);
        } else {
            presented = gx::render_execute_smooth(b);
        }
        if (presented) {
            // macOS (GL on Metal) only presents correctly with the window framebuffer bound.
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            if (!g_eye_mode) settings::finish_frame(win);
            perf::drawn();
            if (record::active()) {
                int rw, rh;
                SDL_GL_GetDrawableSize(win, &rw, &rh);
                record::frame(0, rw, rh);
            }
            SDL_GL_SwapWindow(win);
            perf::shown(gx::render_internal_scale(), dw, dh);
            frames++;
            auto now = std::chrono::steady_clock::now();
            double secs = std::chrono::duration<double>(now - t0).count();
            if (secs >= 2.0) {
                char title[128];
                snprintf(title, sizeof(title), GCN_APP_LABEL " - %.1f fps", frames / secs);
                SDL_SetWindowTitle(win, title);
                frames = 0;
                t0 = now;
            }
        } else perf::drawn();
    }
    record::finish();
    input_log_end();
    input_map_shutdown();
    threads_request_quit();
    plat_exit_now(0);
}
