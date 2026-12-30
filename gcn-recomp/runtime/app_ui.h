#pragma once
// For a game that is only the stage of an app of ours (host_ui::g_app): the app's own screen,
// drawn over the picture on the frontend's thread, and what the user does with it.
#include <cstdint>
#include <string>

namespace app_ui {
struct Rect { float x, y, w, h; bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; } };
struct Event {
    enum Kind { Move, Down, Up, Wheel, Key } kind;
    float x, y;        // the pointer, in the window's pixels
    int button;        // 1 left, 2 middle, 3 right
    float wheel;
    int key;           // SDL's code: a letter is its lower case
};
struct App {
    void (*draw)(int w, int h);
    void (*event)(const Event& e);
};
extern const App* g_ui;

// While drawing. Colours are 0xRRGGBBAA.
void box(Rect r, uint32_t left, uint32_t right);
inline void box(Rect r, uint32_t c) { box(r, c, c); }
void quad(const float xy[8], uint32_t c);                       // corners in a Z: 0 1 / 2 3
void line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void text(const std::string& s, float x, float y, float h, uint32_t c);
float text_width(const std::string& s, float h);
void image(Rect r, float u0, float v0, float u1, float v1, uint32_t tint);   // of the art
void set_art(int w, int h, const uint32_t* rgba);               // bytes in the order R G B A
Rect picture(bool* wide);                                       // where in the window the game's picture is
void open_settings();
bool settings_open();
void quit();
}  // namespace app_ui
