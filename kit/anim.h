// Movements: reading them from files made elsewhere or from the games' creatures, and putting them on a skeleton of the games'.
#pragma once
#include "fit.h"

namespace lk2 {
struct Clip {                          // thirty frames a second
    std::string name; int frames = 0;  // its length; there is one more picture than that
    std::vector<int16_t> turn;         // for each picture and bone, how it has turned from rest: a quaternion, x y z w
    std::vector<V3> at;                // for each picture, where the hips are
    std::vector<V3> travel;            // and how far it has gone, if the file tells them apart
};
struct ClipSet { std::string name; std::vector<SrcBone> bones; std::vector<int> role; int base = 0; std::vector<Clip> clips; };   // base: the hips, or what stands for them

struct Move {                          // instead of one of a creature's own animations
    int set = -1, clip = 0;            // from the maker's own files,
    std::string from; int number = 0;  // or a creature of the game's, and its animation's number
    float seconds = 0;                 // how long it takes; 0 as long as what it replaces, so that hits and sounds still match
    float begin = 0, end = 1;          // the part of it that's used
    int travel = 0;                    // how far it carries the creature: 0 as what it replaces, 1 as the clip, 2 not at all
    float yaw = 0;
    bool operator==(const Move& o) const = default;
};
struct Slot { int number; const char *name, *help; };
const std::vector<Slot>& slots(int game);          // what the numbers mean
std::string slot_name(int game, int number);

// For reading: turns as x y z w, and putting a clip together. world(f, out): where each bone is in picture f; rest: at rest.
struct Q { float x = 0, y = 0, z = 0, w = 1; };
M34 matrix(Q q);
Q blend(Q a, Q b, float t);
void settle(ClipSet* s);
void sample(ClipSet* s, Clip* c, int frames, const std::vector<M34>& rest, const std::function<void(int, std::vector<M34>*)>& world);

bool import_clips(const std::string& path, ClipSet* out, std::string* why);
ClipSet clips_of(const Creature& c, int number);   // one of its animations
// map: for each of the clip's bones, the skeleton's, or empty to find them. old: what it replaces.
Anim retarget(const Creature& rig, const Anim& old, const ClipSet& s, int clip, const std::vector<int>& map, const Move& m);
bool same_bones(const Model& a, const Model& b);
Anim stretch(const Anim& old, const Anim& by, const Move& m);   // the same between creatures with the same bones, which loses nothing
Bytes write_anim(const Anim& a, const Bytes& old); // old: the animation it replaces, as it's written
Bytes pack_clips(const ClipSet& s);
bool unpack_clips(const Bytes& b, ClipSet* s);
}  // namespace lk2
