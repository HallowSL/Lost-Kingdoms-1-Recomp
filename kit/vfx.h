// What happens while a creature moves (hits, sounds, effects), and the effects themselves.
#pragma once
#include "anim.h"

namespace lk2 {
// ---- What happens when, in each animation
enum { EV_HIT = 1, EV_FX = 2, EV_SOUND = 3, EV_OTHER = 4 };
struct Event {
    int16_t w[20] = {};   // as the games keep it: [0] the kind x 256, [2] when, [3] how long, [4] the bone, [5..7] how far from it, then by kind
    int fx = -1;          // one of the maker's effects, instead of w[11]
    int kind() const { return (uint16_t)w[0] >> 8; }
    bool operator==(const Event& o) const = default;
};
struct Timeline { Bytes head; std::map<int, std::vector<Event>> at; };   // by the animation's number
bool read_timeline(const Bytes& b, Timeline* t);
Bytes write_timeline(const Timeline& t);
// The joints an event can hang on: the animation's own, by their place in it, and the model's bone for each (-1 none).
std::vector<M34> joints(const Anim& a, float frame);

// ---- Effects
struct FxTable {
    int game = 0; std::vector<Bytes> fx;           // as the game keeps them, by number
    std::map<int, Texture> pics;                    // the pictures they use, by number
    std::vector<Bytes> shapes;                      // and the solid shapes
    bool ok() const { return !fx.empty(); }
};
bool read_effects(int game, const std::function<bool(const std::string&, Bytes*)>& read, FxTable* out);
std::string fx_name(int game, int id);             // "" if it has none

struct FxPicture { Image im; int across = 1, down = 1; };   // more than one: pictures shown one after another
struct FxEdit {                                     // an effect of the maker's, starting from one of the game's
    int base = 0; std::string name;
    float size = 1, time = 1, speed = 1, tint[3] = {1, 1, 1};   // over all of it
    std::map<std::string, float> v;                 // what else was changed: "layer.key" or "layer.key.part"
    std::map<int, int> own;                         // layers that show one of the maker's pictures
    bool operator==(const FxEdit& o) const = default;
};
enum FxKind { FX_NUMBER, FX_WHOLE, FX_TICK, FX_CHOICE, FX_COLOUR, FX_THREE };
struct FxField { const char *key, *group, *label, *help; FxKind kind; float lo, hi; std::vector<const char*> names; };
struct FxLayer {
    Bytes data; int id = 0;                         // what the game keeps for it
    bool sprite = true;                             // a flat picture; otherwise a shape of the game's
    bool shape = false;                             // or nothing to see
};
std::vector<FxLayer> fx_layers(const FxTable& t, int base);   // the game's own, unchanged
const std::vector<FxField>& fx_fields(int game);
bool fx_has(int game, const FxLayer& l, const FxField& f);
float fx_get(int game, const FxLayer& l, const FxField& f, int part = 0);
void fx_set(int game, FxLayer* l, const FxField& f, int part, float v);
std::vector<FxLayer> fx_made(const FxTable& t, const FxEdit& e, const std::vector<FxPicture>& pics);   // with the changes in
int fx_picture(int game, const FxLayer& l);         // the number of its picture, or of its shape
bool fx_shape(const FxTable& t, int i, Creature* out); // with its pictures
// Into the game's file: each becomes a number of its own. The maker's pictures go along in the creature's file.
class FxWriter {
public:
    bool open(int game, const std::function<bool(const std::string&, Bytes*)>& read, std::string* why);
    int add(const FxEdit& e, const std::vector<FxPicture>& pics, const std::map<int, int>& ids, std::string* why);   // ids: of the first picture of each layer that has one of the maker's. Its number, or -1
    Bytes file() const;
    bool changed = false; FxTable table;
private:
    Bytes file_; int part_ = 0; size_t own_ = 0;
};
std::vector<Image> fx_frames(const FxPicture& p, bool glows = false);   // ready for the game
bool fx_glows(int game, const FxLayer& l);

// ---- A look at one
struct Sprite { V3 at; float w = 0, h = 0, deep = 0, roll = 0; bool solid = false, screen = false; float age = 0; uint8_t rgba[4] = {255, 255, 255, 255}; int layer = 0, frame = 0, blend = 1; bool flat = false; M34 m; };
// Everything of it there is to see, a number of frames after it starts. Where it hangs, then and now. ev: what started it.
std::vector<Sprite> fx_sprites(int game, const std::vector<FxLayer>& l, int frame, const M34& then, const M34& now, int seed, const Event* ev = nullptr);
// What the event that starts it decides, in the second game: 1 its colour (w[17..19]), 2 how many (w[12]).
int fx_asks(int game, const std::vector<FxLayer>& l);
int fx_length(int game, const std::vector<FxLayer>& l);   // in frames
struct Solid { Creature c; std::vector<Image> im; std::vector<char> glows; bool ok = false; };
Solid fx_solid(const FxTable& t, int i);
void draw_sprites(Image* to, const View& v, const std::vector<Sprite>& s, const std::function<const Image*(int layer, int frame)>& pic, const std::function<const Solid*(int layer)>& solid = nullptr);
}  // namespace lk2
