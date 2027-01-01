#include "vfx.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "fit.h"

namespace lk2 {
static bool fail(std::string* w, const std::string& s) { if (w) *w = s; return false; }
static float rf(const uint8_t* p) { const uint32_t v = rd32(p); float f; memcpy(&f, &v, 4); return std::isfinite(f) ? f : 0; }
static void wf(uint8_t* p, float f) { uint32_t v; memcpy(&v, &f, 4); wr32(p, v); }

// ---- What happens when. The games number these from the standing animation, which is part 5 of the file.
bool read_timeline(const Bytes& b, Timeline* t) {
    *t = {}; if (b.size() < 16) return false; const uint32_t n = rd32(&b[4]); if (n > 200 || 16 + n * 8 > b.size()) return false; t->head.assign(b.begin(), b.begin() + 16);
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t* q = &b[16 + i * 8]; const uint32_t c = rd16(q + 2), at = rd16(q + 4); if (at + c * 40 > b.size()) return false;
        auto& v = t->at[rd16(q) + 5]; for (uint32_t k = 0; k < c; k++) { Event e; for (int j = 0; j < 20; j++) e.w[j] = (int16_t)rd16(&b[at + k * 40 + j * 2]); v.push_back(e); }
    }
    return true;
}
Bytes write_timeline(const Timeline& t) {
    Bytes b = t.head; if (b.size() < 16) b.resize(16); std::vector<std::pair<int, const std::vector<Event>*>> a; for (auto& [n, v] : t.at) if (!v.empty() && n >= 5) a.push_back({n, &v});
    wr32(&b[4], (uint32_t)a.size()); b.resize(16 + a.size() * 8);
    for (size_t i = 0; i < a.size(); i++) {
        const size_t at = b.size(), c = std::min<size_t>(a[i].second->size(), (65500 - std::min<size_t>(at, 65500)) / 40); uint8_t* q = &b[16 + i * 8]; wr16(q, (uint16_t)(a[i].first - 5)); wr16(q + 2, (uint16_t)c); wr16(q + 4, (uint16_t)at); wr16(q + 6, 0);
        b.resize(at + c * 40); for (size_t k = 0; k < c; k++) for (int j = 0; j < 20; j++) wr16(&b[at + k * 40 + j * 2], (uint16_t)(*a[i].second)[k].w[j]);
    }
    while (b.size() & 31) b.push_back(0); return b;
}
std::vector<M34> joints(const Anim& a, float f) {
    std::vector<M34> w(a.tracks.size());
    for (size_t i = 0; i < a.tracks.size(); i++) { const Track& t = a.tracks[i]; w[i] = euler(at(t.turn.data(), t.turn.size(), f, true), at(t.move.data(), t.move.size(), f, true), t.scale.empty() ? V3{1, 1, 1} : at(t.scale.data(), t.scale.size(), f, false)); if (t.parent >= 0) w[i] = mul(w[t.parent], w[i]); }
    return w;
}

// ---- The effects in game/rune.pdg
static Bytes part_of(const Pack& p, size_t i) { return i < p.at.size() && p.at[i] ? Bytes(p.bytes.begin() + p.at[i], p.bytes.begin() + p.at[i] + p.size[i]) : Bytes{}; }
static const int kPart[3] = {0, 4, 3}, kPics[3] = {0, 2, 1}, kShapes[3] = {0, 1, 0};
static bool split_effects(int game, const Bytes& b, std::vector<Bytes>* fx) {
    fx->clear();
    if (game == 2) { if (b.size() < 32) return false; const uint32_t n = rd32(&b[8]); if (n > 20000 || 32 + n * 0x180 > b.size()) return false; for (uint32_t i = 0; i < n; i++) fx->push_back(Bytes(b.begin() + 32 + i * 0x180, b.begin() + 32 + (i + 1) * 0x180)); return n > 0; }
    if (b.size() < 8 + 256 * 4) return false;
    for (int i = 0; i < 256; i++) { const uint32_t at = rd32(&b[8 + i * 4]); if (at + 8 > b.size()) return false; const uint32_t n = std::clamp(rd32(&b[at + 4]), 1u, 8u), len = 0xC0 + n * 0x420; if (at + len > b.size()) return false; fx->push_back(Bytes(b.begin() + at, b.begin() + at + len)); }
    return true;
}
bool read_effects(int game, const std::function<bool(const std::string&, Bytes*)>& read, FxTable* out) {
    *out = {}; out->game = game; Bytes b; Pack p; if (!read("game/rune.pdg", &b) || !read_pack(b, 0, &p)) return false;
    const Bytes f = part_of(p, kPart[game]); if (!split_effects(game, f, &out->fx)) { out->fx.clear(); return false; }
    const Bytes t = part_of(p, kPics[game]); Pack q; if (read_pack(t, 0, &q)) for (size_t i = 0; i < q.at.size(); i++) { Texture x; if (q.at[i] && read_gtx(&q.bytes[q.at[i]], q.bytes.size() - q.at[i], &x)) out->pics[x.id] = x; }
    const Bytes h = part_of(p, kShapes[game]); if (read_pack(h, 0, &q)) for (size_t i = 0; i < q.at.size(); i++) out->shapes.push_back(part_of(q, i));
    return true;
}
std::string fx_name(int game, int id) {
    static const char* const one[] = {"Dust cloud", "Glow when an item card is used", "Footsteps", "Black smoke", "Hit", "Snow cloud", "Hit, fire", "Katia's footsteps", "Card flames", "Ripples", "Heavy ripples", "Heavy dust", "Stars", "Hit, odd element", "Hit, earth", "Hydra: poison everywhere", "Katia's blood", "Footsteps, walking", "Nothing", "Bits of grass",
        "Snow", "Rain", "Wind", "", "Lake being cleansed", "Gem light", "Heavy snow cloud", "Ghoul: poison ball", "Light of things lying about", "Fairy sparkle", "Campfire smoke", "Beam", "Necromancer: skull missile", "Fire Golem: missile", "Cursed elephant: earthquake", "Necromancer: band of runes", "Red Dragon: fire breath", "Spear shock wave", "Heavy footsteps", "Flame sparks",
        "Terror Raven: feathers", "Water bubbles", "Light when an item card is used", "Mandragora: scream", "Cat Mage: pillar of fire", "Left Cancer: bubbles", "Trail of a blade", "Will-o'-the-Wisp: ball lightning", "Will-o'-the-Wisp: explosion", "Maelstrom: whirlwind", "Very heavy dust", "Soul leaving the dead", "Fairy: blown kiss", "Very heavy footsteps", "Very heavy ripples", "Wraith: falling ice", "Kamaitachi: wind cutter", "Very heavy snow cloud", "Dragon Zombie: breath", "Genbu: lava missile",
        "Crystal Rose: laser", "Handstand: sound waves", "Treant Master: homing flame", "Lich: pillar of fire", "Fountain", "Key sparkle", "Banshee: ghost shot", "Life stolen", "Siren: notes", "Mushroom spores", "Hit, general", "Hit, for things", "Shaking", "Yellow Butterfly: scales", "Lycanthrope: whirlwind", "Night Sniper: arrow", "Mind Flayer: magic circle", "Hobgoblin: poison gas", "Behemoth: cracked ground", "Fenrir: ball of light (flat)",
        "Griffon: whirlwind", "Black Dragon: breath", "Ifrit: fireball", "Kraken: ice", "Black Dragon: gathering breath", "HP healed", "Huge Spider: falling web", "Capture: caught", "Capture: thrown", "Seiryu: icicle", "Soul set free", "Barrel bursting", "Skeleton missile breaking", "Fog", "Fireball", "Fenrir: ball of light", "Hit, wood", "Ice Golem: ice cannon", "Virus Rat: gas", "Nightmare: poison gas",
        "Changed by the Enchanter", "Slowed: hands", "Fire Gargoyle: eight ways", "Lightning (control)", "Lightning", "Magma spout (control)", "Fire Golem: ring of fire (flat)", "Fire Golem: ring of fire", "Fire Golem: shock wave", "Beelzebub: attack (control)", "Beelzebub: attack", "Healing leaves", "Kyubi: homing flame", "Tackle shock wave", "Tiger Mage: fireball", "Fire Gargoyle: fire pole", "Antoinette: needles", "God of Creation: orbs", "Behemoth: beam", "Vampire: bats",
        "Vampire: death to all", "Missile smoke", "Sand Worm: sand", "Sphinx: sound waves", "Evil Eye: laser", "Flame Brain: electric shock", "Jack-o'-Lantern: turning fire", "Jack-o'-Lantern: straight fire", "Hydra: poison breath", "Marionette Master: threads", "Desert dust", "Light on a sword's trail", "Magma spout", "Lycanthrope: energy wave", "Glow", "Cockatrice: stone gas", "Hit, water", "Glow, solid", "Beelzebub: cloud", "Antoinette: whirlwind",
        "Key after-image", "Cockatrice: stone gas (place)", "Cat Mage: triangle", "Cat Mage: great magic", "MP healed", "Cards given back", "Homing flame with a shape", "Splash, sideways", "Line", "Stone Head: meteor", "After-image", "Beelzebub: poison rain", "Changed abilities", "Energy wave sparks", "Water spirit: cold", "Heavy black smoke", "Fire spirit: hot wind", "Earth spirit: dust", "Heavy bits of grass", "Wood spirit: leaves",
        "Wraith: ice on the ground", "Barrier", "Ice spirit: appearing", "Fire spirit: appearing", "Earth spirit: appearing", "Wood spirit: appearing", "Spirits together: explosion", "Huge Spider: web on the ground", "God of Destruction: throw", "God of Destruction: explosion", "Bees", "Spirits together: explosion, harmless", "Glow, with the animation", "Lava bullet", "Gem used", "Red Dragon: fire breath (enemy)", "Splash, upwards", "Item card sparkle", "Homing flame, red", "Katia's footprints",
        "Sea Monk: healing", "Fireball, with the animation", "Water Walk: healing", "Dragonoid: whip bomb", "Stronger: fire smoke", "Stronger: heavy fire smoke", "Stronger: very heavy fire smoke", "Faster: feathers", "Faster: heavy feathers", "Faster: very heavy feathers", "Beelzebub: poison rain ripples", "Fenrir against earth", "Ice Golem against fire", "Behemoth against water", "Kyubi against wood", "Jack-o'-Lantern: blowing itself up", "Thunder (control)", "Changed by the Lumberjack", "Changed by the Treant Master", "Doppelganger: soul pulled out",
        "Water spirit (control)", "Fire spirit (control)", "Earth spirit (control)", "Wood spirit (control)", "Thunder", "Strong against its element", "Blue fairy caught", "Very heavy black smoke", "Very heavy bits of grass", "Line, plain", "Wall of fireballs", "Will-o'-the-Wisp: ball lightning, changed", "Torch flame", "Torch light"};
    (void)id;    if (game == 1 && id >= 0 && id < (int)(sizeof one / sizeof *one)) return one[id]; return "";
}

// ---- What can be changed
enum At { I32, F32, V3F, V3S, RGBA, BIT, U8, U16, BLEND1, FRAMES1, ONCE1, WIDE2 };
struct Def { FxField f; At how; int at; uint32_t mask; int need; uint32_t need_mask; };   // need: only if that flag is on
static const std::vector<Def>& defs(int game) {
    static const std::vector<const char*> glow1{"Solid", "Glowing", "See-through"}, glow2{"Solid", "Glowing", "Darkening", "See-through"}, yes{"No", "Yes"}, flip{"No", "In order", "In order, from anywhere"}, face{"To the camera", "As it lies"};
    static const std::vector<Def> two{
        {{"blend", "Look", "Kind of light", "Glowing adds its light to what's behind it, so black is see-through.", FX_CHOICE, 0, 3, glow2}, I32, 0x18}, {{"frames", "Look", "Frames shown", "How many pictures in a row are shown, one each 30th of a second.", FX_WHOLE, 1, 32}, I32, 0x170}, {{"mixed", "Look", "Shuffle the frames", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x00400000}, {{"start", "Look", "Start on any frame", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x00800000},
        {{"face", "Look", "Faces", "", FX_CHOICE, 0, 1, face}, BIT, 0x24, 0x2000}, {{"top", "Look", "Shows through things", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x1000},
        {{"life", "Time", "Lasts", "", FX_TICK, 1, 600}, I32, 0x14}, {{"again", "Time", "Over and over", "Until the creature goes, or the event ends.", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x00100000},
        {{"colour0", "Colour", "At first", "", FX_COLOUR, 0, 1}, RGBA, 0xE0}, {{"ctime1", "Colour", "Changes over", "0: it never changes.", FX_TICK, 0, 600}, I32, 0xF4}, {{"colour1", "Colour", "...to", "", FX_COLOUR, 0, 1}, RGBA, 0xE4, 0, 0xF4, ~0u}, {{"ctime2", "Colour", "...and then over", "0: it stays like that.", FX_TICK, 0, 600}, I32, 0xF8, 0, 0xF4, ~0u}, {{"colour2", "Colour", "...to", "", FX_COLOUR, 0, 1}, RGBA, 0xE8, 0, 0xF8, ~0u},
        {{"fade", "Colour", "Fades at the end", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x20}, {{"fadefrom", "Colour", "...from", "", FX_TICK, 0, 600}, I32, 0x150, 0, 0x24, 0x20},
        {{"size0", "Size", "At first", "Times the picture's own size: across, up, and deep for solid shapes.", FX_THREE, -500, 500}, V3F, 0xA0}, {{"stime1", "Size", "Changes over", "0: it never changes.", FX_TICK, 0, 600}, I32, 0xD8}, {{"size1", "Size", "...to", "", FX_THREE, -500, 500}, V3F, 0xB0, 0, 0xD8, ~0u}, {{"stime2", "Size", "...and then over", "0: it stays like that.", FX_TICK, 0, 600}, I32, 0xDC, 0, 0xD8, ~0u}, {{"size2", "Size", "...to", "", FX_THREE, -500, 500}, V3F, 0xC0, 0, 0xDC, ~0u},
        {{"many", "Many at once", "More than one", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 1}, {{"most", "Many at once", "Extra ones, at most", "", FX_WHOLE, 0, 60}, I32, 0x04, 0, 0x24, 1}, {{"least", "Many at once", "Extra ones, at least", "", FX_WHOLE, 0, 60}, I32, 0x08, 0, 0x24, 1},
        {{"place", "Place", "From the bone", "Across, up, forward.", FX_THREE, -9000, 9000}, V3F, 0x30}, {{"scatter", "Place", "Scattered", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x00200000}, {{"box", "Place", "...this far", "", FX_THREE, 0, 9000}, V3F, 0x10C, 0, 0x24, 0x00200000}, {{"follow", "Place", "Follows the bone", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x400}, {{"upright", "Place", "Stays upright", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x8000},
        {{"speed", "Movement", "Speed", "In a 30th of a second: across, up, forward.", FX_THREE, -900, 900}, V3F, 0x40}, {{"pull", "Movement", "Changes by", "A minus number in the middle is gravity.", FX_THREE, -90, 90}, V3F, 0x50}, {{"wild", "Movement", "Each its own way", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 2}, {{"spread", "Movement", "...by up to", "", FX_THREE, -900, 900}, V3F, 0x11C, 0, 0x24, 2},
        {{"turn0", "Turning", "At first", "In degrees. The last is the one that turns a flat picture.", FX_THREE, -3600, 3600}, V3F, 0x60}, {{"ttime1", "Turning", "Changes over", "0: it never changes.", FX_TICK, 0, 600}, I32, 0x98}, {{"turn1", "Turning", "...to", "", FX_THREE, -3600, 3600}, V3F, 0x70, 0, 0x98, ~0u}, {{"ttime2", "Turning", "...and then over", "0: it stays like that.", FX_TICK, 0, 600}, I32, 0x9C, 0, 0x98, ~0u}, {{"turn2", "Turning", "...to", "", FX_THREE, -3600, 3600}, V3F, 0x80, 0, 0x9C, ~0u},
        {{"hurts", "Hits", "Hurts on touch", "", FX_CHOICE, 0, 1, yes}, BIT, 0x24, 0x40}, {{"hfrom", "Hits", "...from", "", FX_TICK, 0, 600}, I32, 0x154, 0, 0x24, 0x40}, {{"hto", "Hits", "...to", "", FX_TICK, 0, 600}, I32, 0x158, 0, 0x24, 0x40}, {{"reach", "Hits", "...this far around", "", FX_NUMBER, 0, 9000}, F32, 0x15C, 0, 0x24, 0x40}};
    static const std::vector<Def> one{
        {{"blend", "Look", "Kind of light", "Glowing adds its light to what's behind it, so black is see-through.", FX_CHOICE, 0, 2, glow1}, BLEND1, 0x41}, {{"flip", "Look", "Show frames", "", FX_CHOICE, 0, 2, flip}, U8, 0x3D}, {{"frames", "Look", "Frames shown", "How many pictures in a row are shown.", FX_WHOLE, 1, 32}, I32, 0x1C, 0, 0x3D, 0}, {{"ftime", "Look", "Each for", "", FX_TICK, 1, 60}, I32, 0xAC, 0, 0x3D, 0}, {{"face", "Look", "Faces", "", FX_CHOICE, 0, 1, face}, U8, 0x3C},
        {{"delay", "Time", "Starts after", "", FX_TICK, 0, 600}, I32, 0x340}, {{"delayr", "Time", "...and up to", "More for some, by chance.", FX_TICK, 0, 600}, I32, 0x344}, {{"life", "Time", "Each lasts", "-1: for as long as the creature is there.", FX_TICK, -1, 600}, I32, 0x348}, {{"lifer", "Time", "...and up to", "More for some, by chance.", FX_TICK, 0, 600}, I32, 0x34C},
        {{"colour", "Colour", "Colour", "", FX_COLOUR, 0, 1}, RGBA, 0x9C}, {{"colourr", "Colour", "...and up to", "More for some, by chance.", FX_COLOUR, 0, 1}, RGBA, 0xA0}, {{"kc", "Colour", "Changes", "", FX_CHOICE, 0, 1, yes}, BIT, 0x49 /* the word that ends in 0x4C */, 1}, {{"kc0", "Colour", "...from", "", FX_COLOUR, 0, 1}, RGBA, 0x264, 0, 0x4C, 1}, {{"kc1", "Colour", "...to", "", FX_COLOUR, 0, 1}, RGBA, 0x2A4, 0, 0x4C, 1}, {{"kc2", "Colour", "...and then", "", FX_COLOUR, 0, 1}, RGBA, 0x2E4, 0, 0x4C, 1},
        {{"fadein", "Colour", "Fades in", "", FX_CHOICE, 0, 1, yes}, U8, 0x3F}, {{"fadeout", "Colour", "Fades away", "", FX_CHOICE, 0, 1, yes}, U8, 0x40}, {{"fade", "Colour", "...over", "", FX_TICK, 1, 200}, I32, 0x24},
        {{"size", "Size", "Size", "Times the picture's own size: across, up, and deep for solid shapes.", FX_THREE, -500, 500}, V3F, 0x84}, {{"sizer", "Size", "...and up to", "More for some, by chance.", FX_THREE, 0, 500}, V3F, 0x90}, {{"ks", "Size", "Changes", "", FX_CHOICE, 0, 1, yes}, BIT, 0x49, 2}, {{"ks0", "Size", "...from", "", FX_THREE, -500, 500}, V3F, 0x258, 0, 0x4C, 2}, {{"ks1", "Size", "...to", "", FX_THREE, -500, 500}, V3F, 0x298, 0, 0x4C, 2}, {{"ks2", "Size", "...and then", "", FX_THREE, -500, 500}, V3F, 0x2D8, 0, 0x4C, 2},
        {{"kt0", "Changes take", "The first", "For the colour and size that change.", FX_TICK, 0, 600}, I32, 0x268, 0, 0x4C, 15}, {{"kt1", "Changes take", "The second", "0: there's no second.", FX_TICK, 0, 600}, I32, 0x2A8, 0, 0x4C, 15},
        {{"many", "Many at once", "How many", "", FX_WHOLE, 1, 60}, I32, 0x350}, {{"manyr", "Many at once", "...and up to", "More, by chance.", FX_WHOLE, 0, 60}, I32, 0x354},
        {{"place", "Place", "From the bone", "Across, up, forward.", FX_THREE, -9000, 9000}, V3F, 0x54}, {{"box", "Place", "...and up to", "More for some, by chance.", FX_THREE, -9000, 9000}, V3F, 0x60},
        {{"out", "Movement", "Flies out", "", FX_CHOICE, 0, 1, yes}, U8, 0x36}, {{"speed", "Movement", "Speed", "In a 30th of a second: across, up, forward.", FX_THREE, -900, 900}, V3F, 0x00, 0, 0x36, 0}, {{"wide0", "Movement", "...turned from", "Degrees.", FX_NUMBER, -360, 360}, F32, 0x0C, 0, 0x36, 0}, {{"wide1", "Movement", "...to", "Degrees.", FX_NUMBER, -360, 360}, F32, 0x10, 0, 0x36, 0},
        {{"fall", "Movement", "Drifts or falls", "", FX_CHOICE, 0, 1, yes}, U8, 0x52}, {{"drift", "Movement", "...at", "", FX_THREE, -900, 900}, V3F, 0x1C0, 0, 0x52, 0}, {{"driftr", "Movement", "...and up to", "More for some, by chance.", FX_THREE, -900, 900}, V3F, 0x1CC, 0, 0x52, 0}, {{"pull", "Movement", "...changing by", "A minus number in the middle is gravity.", FX_THREE, -90, 90}, V3F, 0x1F0, 0, 0x52, 0},
        {{"turn", "Turning", "Turned", "In degrees. The last is the one that turns a flat picture.", FX_THREE, -360, 360}, V3S, 0x6C}, {{"turnr", "Turning", "...and up to", "More for some, by chance.", FX_THREE, 0, 360}, V3S, 0x78},
        {{"hurts", "Hits", "Hurts on touch", "", FX_CHOICE, 0, 1, yes}, U8, 0x50}, {{"hfrom", "Hits", "...from", "", FX_TICK, 0, 600}, I32, 0xBC, 0, 0x50, 0}, {{"hto", "Hits", "...to", "-1: until it's gone.", FX_TICK, -1, 600}, I32, 0xC0, 0, 0x50, 0}, {{"reach", "Hits", "...this far around", "", FX_NUMBER, 0, 9000}, F32, 0xC4, 0, 0x50, 0}};
    return game == 1 ? one : two;
}
const std::vector<FxField>& fx_fields(int game) { static std::vector<FxField> f[3]; if (f[game].empty()) for (auto& d : defs(game)) f[game].push_back(d.f); return f[game]; }
static const Def& def(int game, const FxField& f) { const auto& d = defs(game); for (auto& q : d) if (q.f.key == f.key || !strcmp(q.f.key, f.key)) return q; return d[0]; }
static const FxField* field(int game, const std::string& key) { for (auto& f : fx_fields(game)) if (key == f.key) return &f; return nullptr; }
bool fx_has(int game, const FxLayer& l, const FxField& f) {
    const Def& d = def(game, f); const std::string k = f.key; if (!l.sprite && (k == "blend" || k == "frames" || k == "mixed" || k == "start" || k == "face" || k == "flip" || k == "ftime" || k == "top")) return false;
    if (game == 1) { if (k == "kc2" || k == "ks2") { if (!rd32(&l.data[0x2A8])) return false; } if (!l.sprite && !l.shape) return false; return !d.need || (d.need == 0x4C ? (l.data[0x4C] & d.need_mask) != 0 : l.data[d.need] != 0); }
    if (rd32(&l.data[0x1C]) == 4 && (k == "follow" || k == "upright" || k == "face" || k == "top" || k == "speed")) return false;
    return !d.need || rd32(&l.data[d.need]) & d.need_mask;
}
float fx_get(int game, const FxLayer& l, const FxField& f, int p) {
    const Def& d = def(game, f); const uint8_t* b = &l.data[d.at];
    switch (d.how) {
    case I32: return (float)(int32_t)rd32(b); case F32: return rf(b); case V3F: return rf(b + p * 4); case V3S: return (float)(int16_t)rd16(b + p * 2); case RGBA: return b[p] / 255.f; case BIT: return (rd32(b) & d.mask) != 0; case U8: return b[0]; case U16: return rd16(b);
    case BLEND1: return b[0] == 0 ? 0.f : b[2] == 1 ? 1.f : 2.f; default: return 0;
    }
}
void fx_set(int game, FxLayer* l, const FxField& f, int p, float v) {
    const Def& d = def(game, f); uint8_t* b = &l->data[d.at]; v = f.kind == FX_COLOUR ? std::clamp(v, 0.f, 1.f) : std::clamp(v, f.lo, f.hi);
    switch (d.how) {
    case I32: wr32(b, (uint32_t)(int32_t)std::lround(v)); break; case F32: wf(b, v); break; case V3F: wf(b + p * 4, v); break; case V3S: wr16(b + p * 2, (uint16_t)(int16_t)std::lround(v)); break; case RGBA: b[p] = (uint8_t)std::lround(v * 255); break;
    case BIT: wr32(b, v > .5f ? rd32(b) | d.mask : rd32(b) & ~d.mask); break; case U8: b[0] = (uint8_t)std::lround(v); break; case U16: wr16(b, (uint16_t)std::lround(v)); break;
    case BLEND1: { const int k = (int)std::lround(v); b[0] = k ? 1 : 0; b[1] = k == 2 ? 4 : 1; b[2] = k == 2 ? 5 : k ? 1 : 0; l->data[0x45] = 1; l->data[0x46] = 3; l->data[0x47] = k == 0; break; } default: break;
    }
    if (game == 2 && !strcmp(f.key, "frames") && v < 1) wr32(b, 1);
}
bool fx_shape(const FxTable& t, int i, Creature* out) {
    if (i < 0 || i >= (int)t.shapes.size() || t.shapes[i].empty() || !read_body(t.shapes[i], out, nullptr)) return false; std::map<int, bool> have; for (auto& m : out->model.mats) if (auto q = t.pics.find(m.tex); q != t.pics.end() && !have[m.tex]) { have[m.tex] = true; out->tex.push_back(q->second); } return !out->model.tris.empty();
}
int fx_picture(int game, const FxLayer& l) { return !l.sprite && !l.shape ? -1 : game == 1 ? rd16(&l.data[0x358]) : (int)rd32(&l.data[0x20]); }
static void set_picture(int game, FxLayer* l, int id) { if (game == 1) wr16(&l->data[0x358], (uint16_t)id); else wr32(&l->data[0x20], (uint32_t)id); }

std::vector<FxLayer> fx_layers(const FxTable& t, int base) {
    std::vector<FxLayer> r; if (base < 0 || base >= (int)t.fx.size()) return r;
    if (t.game == 1) { const Bytes& b = t.fx[base]; for (size_t at = 0xC0; at + 0x420 <= b.size(); at += 0x420) { FxLayer l; l.id = base; l.data.assign(b.begin() + at, b.begin() + at + 0x420); l.sprite = l.data[0x35A] == 1; l.shape = l.data[0x35A] == 0; r.push_back(l); } return r; }
    const std::function<void(int)> add = [&](int i) {
        if (i < 0 || i >= (int)t.fx.size() || r.size() >= 12) return; for (auto& l : r) if (l.id == i) return;
        FxLayer l; l.id = i; l.data = t.fx[i]; const uint32_t k = rd32(&l.data[0x1C]); l.sprite = k == 0 || k == 4; l.shape = k == 1; r.push_back(l); add((int)rd32(&l.data[0xFC])); add((int)rd32(&l.data[0x100])); };
    add(base); return r;
}
static void over_all(int game, FxLayer* l, const FxEdit& e) {
    uint8_t* b = l->data.data(); auto three = [&](int at, float k) { for (int i = 0; i < 3; i++) wf(b + at + i * 4, rf(b + at + i * 4) * k); }; auto time = [&](int at) { const int32_t v = (int32_t)rd32(b + at); if (v > 0) wr32(b + at, (uint32_t)std::max(1L, std::lround(v * e.time))); };
    auto tint = [&](int at) { for (int i = 0; i < 3; i++) b[at + i] = (uint8_t)std::clamp(b[at + i] * e.tint[i] + .5f, 0.f, 255.f); };
    const float s = e.size, t = e.time, v = e.speed * s / t, a = v / t; if (s == 1 && t == 1 && e.speed == 1 && e.tint[0] == 1 && e.tint[1] == 1 && e.tint[2] == 1) return;
    if (game == 2) {
        const bool flat = rd32(b + 0x1C) == 4; three(0xA0, s); three(0xB0, s); three(0xC0, s); if (!flat) { three(0x30, s); three(0x10C, s); three(0x40, v); three(0x11C, v); three(0x50, a); }
        if (t != 1) for (int at : {0x14, 0x98, 0x9C, 0xD8, 0xDC, 0xF4, 0xF8, 0x150, 0x154, 0x158}) time(at); tint(0xE0); tint(0xE4); tint(0xE8); return;
    }
    three(0x84, s); three(0x90, s); three(0x54, s); three(0x60, s); for (int k = 0; k < 4; k++) { three(0x258 + k * 64, s); three(0x240 + k * 64, s); } wf(b + 0xB0, rf(b + 0xB0) * s); three(0x00, v); three(0x1C0, v); three(0x1CC, v); three(0x1F0, a); three(0x1FC, a);
    if (t != 1) { for (int at : {0x340, 0x344, 0x348, 0x34C, 0x24, 0x28, 0x2C, 0xAC, 0xBC, 0xC0, 0x238, 0x268, 0x2A8, 0x2E8, 0x328}) time(at); } tint(0x9C); tint(0xA0); for (int k = 0; k < 4; k++) tint(0x264 + k * 64);
}
static int longest(const Texture& t) { return std::max(t.w, t.h); }
std::vector<FxLayer> fx_made(const FxTable& t, const FxEdit& e, const std::vector<FxPicture>& pics) {
    auto r = fx_layers(t, e.base);
    for (size_t i = 0; i < r.size(); i++) {
        for (int pass = 0; pass < 2; pass++) for (auto& [k, v] : e.v) {   // the switches first: others depend on them
            int l = 0, c = 0; char key[32]; const int n = sscanf(k.c_str(), "%d.%31[a-z0-9].%d", &l, key, &c); if (n < 2 || l != (int)i || c < 0 || c > 3) continue;
            if (!strcmp(key, "picture") || !strcmp(key, "shape")) { if (key[0] == 'p' ? r[i].sprite : r[i].shape) set_picture(t.game, &r[i], (int)v); continue; } const FxField* f = field(t.game, key); if (f && (f->kind == FX_CHOICE) == (pass == 0)) fx_set(t.game, &r[i], *f, n == 3 ? c : 0, v);
        }
        over_all(t.game, &r[i], e);
        if (auto o = e.own.find((int)i); o != e.own.end() && o->second >= 0 && o->second < (int)pics.size() && r[i].sprite && pics[o->second].im.ok()) {   // as big as the picture it stands for
            const auto q = t.pics.find(fx_picture(t.game, r[i])); const auto f = fx_frames(pics[o->second]); const float k = q != t.pics.end() && !f.empty() ? (float)longest(q->second) / std::max(f[0].w, f[0].h) : 1; uint8_t* b = r[i].data.data();
            auto two = [&](int at) { for (int j = 0; j < 2; j++) wf(b + at + j * 4, rf(b + at + j * 4) * k); }; if (t.game == 2) { two(0xA0); two(0xB0); two(0xC0); wr32(b + 0x170, (uint32_t)std::max<size_t>(f.size(), 1)); } else { two(0x84); two(0x90); for (int j = 0; j < 4; j++) two(0x258 + j * 64); wr32(b + 0x1C, (uint32_t)std::max<size_t>(f.size(), 1)); if (f.size() > 1) { if (!b[0x3D]) b[0x3D] = 1; if ((int32_t)rd32(b + 0xAC) < 1) wr32(b + 0xAC, 2); } else b[0x3D] = 0; }
        }
    }
    return r;
}
bool fx_glows(int game, const FxLayer& l) { return l.sprite && (game == 1 ? l.data[0x41] != 0 && l.data[0x43] == 1 : rd32(&l.data[0x18]) == 1); }
std::vector<Image> fx_frames(const FxPicture& p, bool glows) {
    std::vector<Image> r; if (!p.im.ok()) return r; const int a = std::clamp(p.across, 1, 16), d = std::clamp(p.down, 1, 16), w = p.im.w / a, h = p.im.h / d; if (w < 1 || h < 1) return r; const int most = a * d > 8 ? 64 : 128; auto p2 = [&](int n) { int k = 8; while (k < n && k < most) k *= 2; return k; };
    for (int y = 0; y < d; y++) for (int x = 0; x < a && r.size() < 64; x++) { Image c; c.w = w; c.h = h; c.rgba.resize((size_t)w * h * 4); for (int j = 0; j < h; j++) memcpy(&c.rgba[(size_t)j * w * 4], &p.im.rgba[((size_t)(y * h + j) * p.im.w + x * w) * 4], (size_t)w * 4); r.push_back(resize(c, p2(w), p2(h))); }
    if (glows) for (Image& c : r) for (size_t i = 0; i + 3 < c.rgba.size(); i += 4) { for (int j = 0; j < 3; j++) c.rgba[i + j] = (uint8_t)(c.rgba[i + j] * c.rgba[i + 3] / 255); c.rgba[i + 3] = 255; }   // light is added as it is, however solid
    return r;
}

bool FxWriter::open(int game, const std::function<bool(const std::string&, Bytes*)>& read, std::string* why) {
    if (table.ok()) return true; if (!read("game/rune.pdg", &file_) || !read_effects(game, read, &table)) return fail(why, "The game's effects can't be read from the disc."); own_ = 0; return true;
}
int FxWriter::add(const FxEdit& e, const std::vector<FxPicture>& pics, const std::map<int, int>& ids, std::string* why) {
    auto l = fx_made(table, e, pics); if (l.empty()) { fail(why, "An effect in it isn't in the game."); return -1; }
    for (size_t i = 0; i < l.size(); i++) if (auto o = ids.find((int)i); o != ids.end() && l[i].sprite) set_picture(table.game, &l[i], o->second);
    if (table.game == 1) {   // the numbers from 214 on are empty
        const int id = 214 + (int)own_; if (id > 255) { fail(why, "There's no room for more effects of your own: the first game has room for 42."); return -1; } own_++; Bytes b(table.fx[e.base].begin(), table.fx[e.base].begin() + 0xC0); wr32(&b[0], (uint32_t)id); b[0x1D] = 0; b[0xAE] = 0; b[0xAF] = 0; for (auto& q : l) b.insert(b.end(), q.data.begin(), q.data.end()); table.fx[id] = b; changed = true; return id;
    }
    const int first = (int)table.fx.size(); if (first + l.size() > 30000) { fail(why, "There's no room for more effects."); return -1; }
    for (auto& q : l) for (int at : {0xFC, 0x100}) { const int k = (int)rd32(&q.data[at]); for (size_t j = 0; j < l.size(); j++) if (l[j].id == k && k >= 0) { wr32(&q.data[at], (uint32_t)(first + j)); break; } }
    for (auto& q : l) table.fx.push_back(q.data); changed = true; return first;
}
Bytes FxWriter::file() const {
    Pack p; if (!read_pack(file_, 0, &p)) return file_; std::vector<Bytes> parts; for (size_t i = 0; i < p.at.size(); i++) parts.push_back(part_of(p, i)); Bytes& b = parts[kPart[table.game]];
    if (table.game == 2) { const uint32_t was = rd32(&b[8]); Bytes n(b.begin(), b.begin() + 32); wr32(&n[8], (uint32_t)table.fx.size()); for (auto& q : table.fx) n.insert(n.end(), q.begin(), q.end()); (void)was; b = n; }
    else {   // where each is, then all of them. What the numbers past 255 are for stays as it was.
        const Bytes old = b; const uint32_t first = rd32(&old[8]); Bytes n(old.begin(), old.begin() + first);
        for (int i = 0; i < 256; i++) { while (n.size() & 31) n.push_back(0); wr32(&n[8 + i * 4], (uint32_t)n.size()); n.insert(n.end(), table.fx[i].begin(), table.fx[i].end()); } while (n.size() & 31) n.push_back(0); wr32(&n[4], (uint32_t)n.size()); b = n;
    }
    return make_pack(parts);
}

// ---- A look at one: the same sums as the games do
struct Dice { uint32_t s; float operator()() { s = s * 1664525 + 1013904223; return (s >> 8 & 0xFFFF) / 65535.f; } };
static V3 v3(const uint8_t* b) { return {rf(b), rf(b + 4), rf(b + 8)}; }
static V3 mix(V3 a, V3 b, float t) { return a + (b - a) * t; }
static V3 keyed(const uint8_t* b, int a0, int a1, int a2, int t1, int t2, int f) { const int p = (int)rd32(b + t1), q = (int)rd32(b + t2); if (p <= 0) return v3(b + a0); if (f < p) return mix(v3(b + a0), v3(b + a1), (float)f / p); if (q <= 0) return v3(b + a1); if (f < p + q) return mix(v3(b + a1), v3(b + a2), (float)(f - p) / q); return v3(b + a2); }
int fx_length(int game, const std::vector<FxLayer>& l) {
    int n = 1; for (auto& q : l) { const uint8_t* b = q.data.data(); if (!q.sprite && !q.shape) continue; if (game == 2) n = std::max(n, rd32(b + 0x24) & 0x00100000 ? 60 : (int)rd32(b + 0x14)); else { const int v = (int)rd32(b + 0x348); n = std::max(n, (int)rd32(b + 0x340) + (int)rd32(b + 0x344) + (v < 0 ? 60 : v) + (int)rd32(b + 0x34C)); } } return std::clamp(n, 1, 600);
}
int fx_asks(int game, const std::vector<FxLayer>& l) { int r = 0; if (game == 2) for (auto& q : l) { if (rd32(&q.data[0x24]) & 0x40000) r |= 1; if (rd32(&q.data[0]) == 6) r |= 2; } return r; }
std::vector<Sprite> fx_sprites(int game, const std::vector<FxLayer>& layers, int f, const M34& then, const M34& now, int seed, const Event* ev) {
    std::vector<Sprite> out; if (f < 0) return out;
    for (size_t li = 0; li < layers.size(); li++) {
        const FxLayer& l = layers[li]; const uint8_t* b = l.data.data(); if (!l.sprite && !l.shape) continue; Dice r{(uint32_t)(seed * 7919 + li * 104729 + 17)};
        if (game == 2) {
            const uint32_t fl = rd32(b + 0x24), kind = rd32(b), how = rd32(b + 0x1C); if (how == 3 || kind == 3 || kind == 4) continue; const int life = std::max(1, (int)rd32(b + 0x14)); int n = 1; if (kind == 6) n = std::max(ev ? (int)ev->w[12] : 12, 1); else if (fl & 1) { const float a = (float)(int)rd32(b + 8), z = (float)(int)rd32(b + 4); n += (int)(a + (z - a) * r()); } n = std::clamp(n, 1, 200);
            for (int i = 0; i < n; i++) {
                V3 vel = v3(b + 0x40), pos; const V3 wild = v3(b + 0x11C), box = v3(b + 0x10C); const float q[7] = {r(), r(), r(), r(), r(), r(), r()};
                if (kind == 6) { const float a = q[0] * 6.2831853f, d = rf(b + 0x34) + (rf(b + 0x30) - rf(b + 0x34)) * q[1]; pos = {std::cos(a) * d, rf(b + 0x38) * q[2], std::sin(a) * d}; vel = pos * (-1.f / life); }
                else { if (fl & 2) vel = vel + (fl & 0x10000 ? wild : V3{wild.x * (q[0] * 2 - 1), wild.y * (q[1] * 2 - 1), wild.z * (q[2] * 2 - 1)}); pos = v3(b + 0x30) - vel; if (fl & 0x200000) pos = pos + V3{box.x * (q[3] * 2 - 1), box.y * (q[4] * 2 - 1), box.z * (q[5] * 2 - 1)}; }
                int t = f; if (t >= life) { if (fl & 0x100000) t %= life; else continue; } const V3 pull = v3(b + 0x50); for (int k = 0; k <= t; k++) { vel = vel + pull; pos = pos + vel; }
                M34 m = fl & 0x400 ? now : then; if (fl & 0x8000) for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) m.m[j][k] = j == k; Sprite s; s.layer = (int)li; s.at = point(m, pos); const V3 z = keyed(b, 0xA0, 0xB0, 0xC0, 0xD8, 0xDC, t), turn = keyed(b, 0x60, 0x70, 0x80, 0x98, 0x9C, t); s.w = z.x; s.h = z.y; s.roll = turn.z * .0174533f; s.blend = (int)rd32(b + 0x18); s.flat = fl & 0x2000 || l.shape; s.solid = l.shape; s.deep = z.z; s.age = (float)t;
                if (s.flat) { s.m = mul(m, mul(euler({}, pos), mul(euler({0, turn.y * .0174533f, 0}), mul(euler({0, 0, turn.z * .0174533f}), euler({turn.x * .0174533f, 0, 0}))))); }
                float c[4]; const int p = (int)rd32(b + 0xF4), w = (int)rd32(b + 0xF8); for (int j = 0; j < 4; j++) { const float c0 = b[0xE0 + j], c1 = b[0xE4 + j], c2 = b[0xE8 + j]; c[j] = p <= 0 ? c0 : t < p ? c0 + (c1 - c0) * t / p : w <= 0 ? c1 : t < p + w ? c1 + (c2 - c1) * (t - p) / w : c2; if (fl & 0x20 && t > (int)rd32(b + 0x150)) c[j] *= 1 - (float)(t - (int)rd32(b + 0x150) - 1) / std::max(1, life - (int)rd32(b + 0x150)); s.rgba[j] = (uint8_t)std::clamp(c[j], 0.f, 255.f); }
                if (fl & 0x40000 && ev) for (int j = 0; j < 3; j++) s.rgba[j] = (uint8_t)std::clamp<int>(ev->w[17 + j], 0, 255); if (how == 4) { s.screen = true; s.at = v3(b + 0x30); s.roll = 0; } const int fr = std::max(1, (int)rd32(b + 0x170)); s.frame = fr < 2 ? 0 : fl & 0x400000 ? (int)(Dice{(uint32_t)(seed + i * 31 + t * 977)}() * fr) % fr : ((fl & 0x800000 ? (int)(q[6] * fr) : 0) + t) % fr; out.push_back(s);
            }
            continue;
        }
        int n = std::max(1, (int)rd32(b + 0x350)); if ((int)rd32(b + 0x354) > 0) n += (int)(r() * (int)rd32(b + 0x354)); n = std::clamp(n, 1, 200);
        auto any = [&](int at, int by) { V3 v = v3(b + at); const V3 w = v3(b + by); v.x += w.x * r(); v.y += w.y * r(); v.z += w.z * r(); return v; };
        for (int i = 0; i < n; i++) {
            V3 pos = any(0x54, 0x60), size = any(0x84, 0x90), drift = any(0x1C0, 0x1CC), pull = any(0x1F0, 0x1FC); if (b[0x53]) size.y = size.z = size.x; V3 turn; for (int k = 0; k < 3; k++) (&turn.x)[k] = (float)(int16_t)rd16(b + 0x6C + k * 2) + (int16_t)rd16(b + 0x78 + k * 2) * r();
            uint8_t c[4]; for (int j = 0; j < 4; j++) c[j] = (uint8_t)(b[0x9C + j] + (int)(b[0xA0 + j] * r())); const int start = (int)rd32(b + 0x340) + (int)(r() * (int)rd32(b + 0x344)), lf = (int)rd32(b + 0x348), life = lf < 0 ? 1 << 20 : lf + (int)(r() * (int)rd32(b + 0x34C)); const float spin = r(), pick = r(); const int t = f - start; if (t < 0 || t >= life) continue;
            V3 vel; if (b[0x36]) { const float a = (rf(b + 0x0C) + (rf(b + 0x10) - rf(b + 0x0C)) * (b[0x37] ? (float)i / n : spin)) * .0174533f; V3 e; (&e.x)[b[0x38] == 0 ? 0 : b[0x38] == 1 ? 1 : 2] = a; const M34 rt = euler(e); vel = dir(rt, v3(b)); pos = pos + vel * rf(b + 0xB0); }
            const int until = (int)rd32(b + 0x238); for (int k = 0; k <= t; k++) { pos = pos + vel; if (b[0x52] && (until == 0 || k <= until)) { drift = drift + pull; pos = pos + drift; } }
            if (const uint8_t kf = b[0x4C]) { int g = t, k = 0; while (k < 3 && (int)rd32(b + 0x268 + k * 64) > 0 && g >= (int)rd32(b + 0x268 + k * 64)) { g -= (int)rd32(b + 0x268 + k * 64); k++; } const int d = (int)rd32(b + 0x268 + k * 64), k2 = d > 0 ? std::min(k + 1, 3) : k; const float u = d > 0 ? (float)g / d : 0;
                if (kf & 2 && !b[0x74]) size = mix(v3(b + 0x258 + k * 64), v3(b + 0x258 + k2 * 64), u); if (kf & 1) for (int j = 0; j < 4; j++) c[j] = (uint8_t)(b[0x264 + k * 64 + j] + (b[0x264 + k2 * 64 + j] - b[0x264 + k * 64 + j]) * u); if (kf & 8) pos = pos + mix(v3(b + 0x240 + k * 64), v3(b + 0x240 + k2 * 64), u); if (kf & 4) for (int j = 0; j < 3; j++) (&turn.x)[j] = (int16_t)rd16(b + 0x24C + k * 64 + j * 2) * (1 - u) + (int16_t)rd16(b + 0x24C + k2 * 64 + j * 2) * u; }
            const int fd = std::max(1, (int)rd32(b + 0x24)); float k = 1; if (b[0x3F] && t < fd) k = (float)t / fd; if (b[0x40] && lf >= 0 && t > life - fd) k = std::min(k, (float)(life - t) / fd); for (uint8_t& q : c) q = (uint8_t)(q * k);
            M34 m = b[0x35C] == 2 || b[0x35E] == 1 ? now : then; if (b[0x35E] == 0) for (int j = 0; j < 3; j++) for (int q = 0; q < 3; q++) m.m[j][q] = j == q;
            Sprite s; s.layer = (int)li; s.at = point(m, pos); s.w = size.x; s.h = size.y; s.roll = turn.z * .0174533f; memcpy(s.rgba, c, 4); s.blend = b[0x41] == 0 ? 0 : b[0x43] == 1 ? 1 : 3; s.flat = b[0x3C] || l.shape; s.solid = l.shape; s.deep = size.z; s.age = (float)t; if (s.flat) s.m = mul(m, mul(euler({}, pos), mul(euler({turn.x * .0174533f, turn.y * .0174533f, 0}), euler({0, 0, turn.z * .0174533f}))));
            if (b[0x3D]) { const int fr = std::max(1, (int)rd32(b + 0x1C)), each = std::max(1, (int)rd32(b + 0xAC)); s.frame = (t / each + (b[0x3D] == 2 ? (int)(pick * fr) : 0)) % fr; } out.push_back(s);
        }
    }
    return out;
}
Solid fx_solid(const FxTable& t, int i) {
    Solid s; s.ok = fx_shape(t, i, &s.c); if (!s.ok) return s; s.im = material_images(s.c.model, s.c.tex);
    for (auto& im : s.im) { size_t dark = 0, clear = 0, n = im.rgba.size() / 4; for (size_t k = 0; k < n; k++) { const uint8_t* q = &im.rgba[k * 4]; dark += q[0] + q[1] + q[2] < 40; clear += q[3] < 128; } s.glows.push_back(n && !clear && dark * 5 > n); }   // those on black are added as light
    return s;
}
static void draw_solid(Image* to, const View& v, const Sprite& s, const Solid& o) {
    const int W = to->w, H = to->h; const Model& m = o.c.model; std::vector<M34> p; if (!o.c.anims.empty()) { const Anim& a = o.c.anims[0]; p = pose(o.c, a, a.frames > 1 ? std::fmod(s.age, a.frames) : 0); for (size_t i = 0; i < p.size(); i++) p[i] = mul(p[i], inverse(m.bones[i].rest)); }
    std::vector<float> X(m.verts.size()), Y(X), Z(X); std::vector<char> ok(m.verts.size()); const float cy = std::cos(v.yaw), sy = std::sin(v.yaw), cp = std::cos(v.pitch), sp = std::sin(v.pitch);
    for (size_t i = 0; i < m.verts.size(); i++) { V3 q = m.verts[i].p; const int b = m.verts[i].bone; if (b >= 0 && b < (int)p.size()) q = point(p[b], q); q = point(s.m, {q.x * s.w, q.y * s.h, q.z * s.deep}); ok[i] = project(v, W, H, q, &X[i], &Y[i]); const V3 c = q - v.centre; Z[i] = c.y * sp + (c.x * sy + c.z * cy) * cp; }
    std::vector<int> order(m.tris.size()); for (size_t i = 0; i < order.size(); i++) order[i] = (int)i; auto far_ = [&](int i) { const auto& t = m.tris[i].v; return Z[t[0]] + Z[t[1]] + Z[t[2]]; }; std::sort(order.begin(), order.end(), [&](int a, int b) { return far_(a) < far_(b); });
    for (int ti : order) {
        const Triangle& t = m.tris[ti]; if (!ok[t.v[0]] || !ok[t.v[1]] || !ok[t.v[2]]) continue; const Image* im = t.mat < (int)o.im.size() && o.im[t.mat].ok() ? &o.im[t.mat] : nullptr; const bool glow = t.mat < (int)o.glows.size() && o.glows[t.mat];
        const float x0 = X[t.v[0]], y0 = Y[t.v[0]], x1 = X[t.v[1]], y1 = Y[t.v[1]], x2 = X[t.v[2]], y2 = Y[t.v[2]], A = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0); if (std::fabs(A) < .2f || (!glow && A > 0 && t.mat < (int)m.mats.size() && !m.mats[t.mat].two_sided)) continue;
        const int lx = std::max(0, (int)std::min({x0, x1, x2})), hx = std::min(W - 1, (int)std::max({x0, x1, x2}) + 1), ly = std::max(0, (int)std::min({y0, y1, y2})), hy = std::min(H - 1, (int)std::max({y0, y1, y2}) + 1); const float al = s.rgba[3] / 255.f; const V3 n = norm(dir(s.m, m.verts[t.v[0]].n)); const float lit = glow ? 1 : .7f + .3f * std::clamp(n.y * .6f + n.z * .4f, -1.f, 1.f);
        for (int y = ly; y <= hy; y++) for (int x = lx; x <= hx; x++) {
            const float fx = x + .5f, fy = y + .5f, a = ((x1 - fx) * (y2 - fy) - (x2 - fx) * (y1 - fy)) / A, b = ((x2 - fx) * (y0 - fy) - (x0 - fx) * (y2 - fy)) / A, g = 1 - a - b; if (a < 0 || b < 0 || g < 0) continue;
            float c[4] = {200, 200, 210, 255}; if (im) { const float u = a * m.verts[t.v[0]].u + b * m.verts[t.v[1]].u + g * m.verts[t.v[2]].u, w = a * m.verts[t.v[0]].v + b * m.verts[t.v[1]].v + g * m.verts[t.v[2]].v; const int iu = std::min(im->w - 1, (int)((u - std::floor(u)) * im->w)), iv = std::min(im->h - 1, (int)((w - std::floor(w)) * im->h)); for (int j = 0; j < 4; j++) c[j] = im->rgba[((size_t)iv * im->w + iu) * 4 + j]; if (c[3] < 128) continue; }
            uint8_t* d = &to->rgba[((size_t)y * W + x) * 4]; if (glow) { for (int j = 0; j < 3; j++) d[j] = (uint8_t)std::min(255.f, d[j] + c[j] * al); d[3] = (uint8_t)std::min(255.f, std::max((float)d[3], std::max({c[0], c[1], c[2]}) * al)); } else { for (int j = 0; j < 3; j++) d[j] = (uint8_t)(d[j] * (1 - al) + c[j] * lit * al); d[3] = (uint8_t)std::min(255.f, d[3] + 255 * al); }
        }
    }
}
void draw_sprites(Image* to, const View& v, const std::vector<Sprite>& sp, const std::function<const Image*(int, int)>& pic, const std::function<const Solid*(int)>& solid) {
    const int W = to->w, H = to->h; const float cy = std::cos(v.yaw), sy = std::sin(v.yaw), cp = std::cos(v.pitch), sip = std::sin(v.pitch); const V3 right{cy, 0, -sy}, up{-sip * sy, cp, -sip * cy};   // the camera's own
    for (const Sprite& s : sp) {
        if (s.solid && solid) if (const Solid* o = solid(s.layer); o && o->ok) { draw_solid(to, v, s, *o); continue; }
        const Image* im = pic(s.layer, s.frame); const bool ring = !im || !im->ok(); const float w = (ring ? 64 : im->w) * .5f * s.w, h = (ring ? 64 : im->h) * .5f * s.h; V3 c[4]; const float ca = std::cos(s.roll), sa = std::sin(s.roll);
        const float ux[4] = {-1, 1, 1, -1}, uy[4] = {1, 1, -1, -1}; for (int i = 0; i < 4; i++) { const float x = ux[i] * w, y = uy[i] * h; if (s.flat) c[i] = point(s.m, {x, y, 0}); else c[i] = s.at + right * (x * ca - y * sa) + up * (x * sa + y * ca); }
        float px[4], py[4]; bool ok = true; if (s.screen) for (int i = 0; i < 4; i++) { px[i] = (s.at.x + ux[i] * s.w * .5f) * W / 640; py[i] = (s.at.y - uy[i] * s.h * .5f) * H / 480; } else for (int i = 0; i < 4; i++) ok = project(v, W, H, c[i], &px[i], &py[i]) && ok; if (!ok) continue;
        if (ring) { for (int i = 0; i < 4; i++) { const int k = (i + 1) & 3, n = (int)std::min(2000.f, std::max(std::fabs(px[k] - px[i]), std::fabs(py[k] - py[i])) + 1); for (int j = 0; j < n; j += 1 + (j % 6 == 5) * 5) { const int x = (int)(px[i] + (px[k] - px[i]) * j / n), y = (int)(py[i] + (py[k] - py[i]) * j / n); if (x >= 0 && y >= 0 && x < W && y < H) { uint8_t* q = &to->rgba[((size_t)y * W + x) * 4]; q[0] = 230; q[1] = 140; q[2] = 60; q[3] = 255; } } } continue; }
        const float ex = px[1] - px[0], ey = py[1] - py[0], gx = px[3] - px[0], gy = py[3] - py[0], A = ex * gy - gx * ey; if (std::fabs(A) < .5f) continue;
        const int lx = std::max(0, (int)std::min({px[0], px[1], px[2], px[3]})), hx = std::min(W - 1, (int)std::max({px[0], px[1], px[2], px[3]}) + 1), ly = std::max(0, (int)std::min({py[0], py[1], py[2], py[3]})), hy = std::min(H - 1, (int)std::max({py[0], py[1], py[2], py[3]}) + 1);
        for (int y = ly; y <= hy; y++) for (int x = lx; x <= hx; x++) {
            const float fx = x + .5f - px[0], fy = y + .5f - py[0], U = (fx * gy - gx * fy) / A, V = (ex * fy - fx * ey) / A; if (U < 0 || V < 0 || U >= 1 || V >= 1) continue;
            const float u = U * im->w - .5f, w_ = V * im->h - .5f; const int iu = (int)std::floor(u), iv = (int)std::floor(w_); const float du = u - iu, dv = w_ - iv; float q[4] = {};
            for (int k = 0; k < 4; k++) { const int xx = std::clamp(iu + (k & 1), 0, im->w - 1), yy = std::clamp(iv + (k >> 1), 0, im->h - 1); const float f = (k & 1 ? du : 1 - du) * (k >> 1 ? dv : 1 - dv); const uint8_t* p = &im->rgba[((size_t)yy * im->w + xx) * 4]; for (int j = 0; j < 4; j++) q[j] += p[j] * f; }
            uint8_t* d = &to->rgba[((size_t)y * W + x) * 4]; for (int j = 0; j < 4; j++) q[j] = q[j] * s.rgba[j] / 255; const float al = q[3] / 255;
            if (s.blend == 1) { for (int j = 0; j < 3; j++) d[j] = (uint8_t)std::min(255.f, d[j] + q[j]); d[3] = (uint8_t)std::min(255.f, std::max((float)d[3], std::max({q[0], q[1], q[2]}))); } else if (s.blend == 2) for (int j = 0; j < 3; j++) d[j] = (uint8_t)std::max(0.f, d[j] - q[j]);
            else if (s.blend == 3) { for (int j = 0; j < 3; j++) d[j] = (uint8_t)(d[j] * (1 - al) + q[j] * al); d[3] = (uint8_t)std::min(255.f, d[3] + q[3]); } else if (al > .02f) { for (int j = 0; j < 3; j++) d[j] = (uint8_t)q[j]; d[3] = 255; }
        }
    }
}
}  // namespace lk2
