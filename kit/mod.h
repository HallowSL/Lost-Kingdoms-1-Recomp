// Custom cards and characters: the file they come in, and what the games are given for them.
// A mod file is a zip: mod.txt, the picture, and the model if it is the maker's own. What
// comes from the games is only named in it, and read from the player's own disc.
#pragma once
#include "vfx.h"

namespace lk2 {
struct Field { const char *key, *label, *help; int at, size; int lo, hi; };   // of a card's record
const std::vector<Field>& fields(int game);

// What the maker changed about a material; what isn't changed stays as it came.
struct MatEdit {
    int image = -2;                   // -1: no picture, just its colour; or another of the source's images
    int sides = -1;                   // 0 seen from outside only, 1 from both sides
    int wrap = -1;                    // past the picture's edges: 0 its edge goes on, 1 it repeats, 2 it mirrors
    float tint[3] = {-1, -1, -1};     // over the picture, or the colour itself without one; -1 as it came
    float cut = -1;                   // how solid a place must be to be seen at all, 0 to 1; 0 makes it all solid
    float shine = -1, sharp = -1;     // the highlight: how bright (0 none) and how small
    float reflect = -1;               // the second game: how much of its surroundings it mirrors, 0 to 1
    float scale[2] = {1, 1}, move[2] = {0, 0};   // of the picture over the surface
    bool operator==(const MatEdit& o) const = default;
};
struct Mod {
    int game = 2; bool character = false;
    std::string uid, name, author, about, attack[3], from;      // from: the file it came from
    int donor = 1;                    // the card it acts like
    std::string rig;                  // character: whose skeleton, "game/ptm/c001.ptm" ("" in the first game: Katia's)
    std::string mesh;                 // "" as the donor looks, "own" its own model, or a model file of the game's
    Source own;                       // if "own"
    std::map<int, MatEdit> mats;      // by their place in the source's materials
    std::map<int, Image> paint;       // textures repainted, by their place in the source's images
    std::vector<ClipSet> clips;       // animations the maker brought along,
    std::map<int, Move> moves;        // and what each of the card's own is replaced with
    std::map<int, std::vector<Event>> events;   // what happens in an animation, where that was changed
    std::vector<FxEdit> fx;           // effects of its own,
    std::vector<FxPicture> fxpics;    // and pictures for them
    Fit fit; bool mapped = false;     // whether the bones were matched by hand
    Image art; bool frame = true;     // the card's picture, and whether it gets the game's frame
    int art_from = 0;                 // or the picture of one of the game's cards
    int copies = 3;                   // given to the player
    std::map<std::string, int> stat;
};
bool save_mod(const Mod& m, const std::string& path, std::string* why);
bool load_mod(const std::string& path, Mod* m, std::string* why);

using ReadFile = std::function<bool(const std::string&, Bytes*)>;
using PutFile = std::function<void(const std::string&, Bytes)>;
struct Placed { std::string name, uid; int slot = 0; bool character = false; int copies = 0; std::string path, rig; };
struct Gave { std::vector<Placed> cards, people; std::vector<std::string> notes; };

std::vector<int> free_slots(int game);
std::string card_file(int game, int n, bool versus);            // "game/ctm/e001.CTM"
std::string katia_rig();                                         // stands for the first game's own Katia
bool read_rig(const ReadFile& read, const std::string& path, Creature* out, std::string* why);   // path as in Mod::rig or mesh
// The animations a mod asks for, in the creature it acts like: both in what's been read of it and in its file.
// fx: the numbers its own effects have been given.
bool rework(const Mod& m, const ReadFile& read, Creature* rig, std::string* why, const std::vector<int>* fx = nullptr);
Timeline timeline_of(const Creature& c);
void stretch_events(std::vector<Event>* v, float by);          // to an animation that takes longer or shorter
// The model a mod asks for, on the skeleton given. tex: numbered from first_id.
bool build(const Mod& m, const ReadFile& read, const Creature& rig, uint16_t first_id, Model* model, std::vector<Texture>* tex, std::string* why);
// How a material of the model comes out, with everything filled in.
MatEdit mat_now(const Mod& m, const Source& src, const Model& built, int i);
Image card_frame(int game, const ReadFile& read, int element);   // with alpha
Image card_art(const Mod& m, const ReadFile& read);              // finished, at the game's size
// The cards in a folder into the game, and a list of the characters. slots: where each has been put before (by uid), kept up to date.
Gave install(int game, const std::vector<Mod>& mods, std::map<std::string, int>* slots, const ReadFile& read, const PutFile& put);
std::vector<Mod> load_folder(const std::string& folder, int game, std::vector<std::string>* notes);
std::vector<std::string> card_names(int game, const ReadFile& read);   // by number, "" for none
}  // namespace lk2
