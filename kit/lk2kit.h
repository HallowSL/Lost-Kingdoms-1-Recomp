// Lost Kingdoms II's models, animations, textures and data tables: reading and writing them.
// Used by the game (to put custom cards and characters in) and by the creator (to make them).
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace lk2 {
using Bytes = std::vector<uint8_t>;

struct V3 { float x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(V3 a, V3 b);
V3 cross(V3 a, V3 b);
float len(V3 a);
V3 norm(V3 a);
struct M34 { float m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}; };
M34 mul(const M34& a, const M34& b);
M34 inverse(const M34& a);
V3 point(const M34& a, V3 v);
V3 dir(const M34& a, V3 v);
M34 euler(V3 r, V3 t = {}, V3 s = {1, 1, 1});   // turns about x, then y, then z
M34 turn_to(V3 from, V3 to);                    // the shortest turn from one direction to another

// ---- Images
struct Image { int w = 0, h = 0; std::vector<uint8_t> rgba; bool ok() const { return w > 0 && h > 0 && rgba.size() == (size_t)w * h * 4; } };
Image resize(const Image& in, int w, int h);
enum { GX_I4 = 0, GX_I8 = 1, GX_IA4 = 2, GX_IA8 = 3, GX_RGB565 = 4, GX_RGB5A3 = 5, GX_RGBA8 = 6, GX_CMPR = 14 };
Image gx_decode(int fmt, const uint8_t* d, size_t n, int w, int h);
Bytes gx_encode(int fmt, const Image& im);       // CMPR or RGB5A3

struct Texture { uint16_t id = 0; int fmt = 0, w = 0, h = 0; Bytes raw; };   // raw: the whole GTX1 block
Image decode(const Texture& t);
Texture encode(uint16_t id, const Image& im, int fmt, int mips, int wrap = 0);   // wrap: 0 stops at the edges, 1 repeats, 2 mirrors
bool read_gtx(const uint8_t* p, size_t n, Texture* out);

// ---- Containers: a size, a count, then where each part is (0 for none).
struct Pack { Bytes bytes; std::vector<uint32_t> at, size; };
bool read_pack(const Bytes& b, size_t at, Pack* out);
Bytes make_pack(const std::vector<Bytes>& parts);

// ---- Models
struct Bone { V3 pos, rot; int parent = -1; uint8_t raw[96] = {}; M34 rest; };
struct Vertex { V3 p, n; float u = 0, v = 0; int bone = 0; uint32_t colour = 0xFFFFFFFF; };   // as it stands at rest
struct Material { uint8_t raw[40] = {}; uint16_t tex = 0; bool two_sided = false, shiny = false, see_through = false;
    float shine = 0, sharp = 0, reflect = 0; int wrap = 1; };   // as written in raw and the texture, for the preview
struct Triangle { int v[3]; int mat; };
struct Model {
    int game = 2;                  // whose way of writing it: Lost Kingdoms 1 or II
    uint8_t head[32] = {};
    std::vector<Bone> bones;
    std::vector<Vertex> verts;
    std::vector<Triangle> tris;
    std::vector<Material> mats;
};
struct Key { float t; V3 v, in, out; };
struct Track { int bone = -1, parent = -1; std::vector<Key> move, turn, scale; };   // parent: in the list of tracks
struct Anim { int number = 0; float frames = 0, fps = 30; std::vector<Track> tracks; };
struct Creature {
    std::vector<Texture> tex;
    Model model;
    std::vector<Anim> anims;
    Bytes file;                    // as read
};
bool read_creature(const Bytes& file, Creature* out, std::string* why, bool with_anims = true);
// The bones as they stand in an animation, in model space, for each bone of the model.
std::vector<M34> pose(const Creature& c, const Anim& a, float frame);
V3 at(const Key* k, size_t n, float t, bool smooth);

// Just the inner file: the model and its animations.
bool read_body(const Bytes& body, Creature* out, std::string* why, bool with_anims = true);
Bytes write_body(const Bytes& body, const Model& m, std::string* why, struct Limits* got);
struct Limits { int verts = 0, tris = 0; size_t bytes = 0; };
// A model of its own on the skeleton, animations and all of another file ("rig").
Bytes write_creature(const Creature& rig, const Model& m, const std::vector<Texture>& tex, std::string* why, Limits* got = nullptr);
Bytes write_model(const Model& m, std::string* why, Limits* got = nullptr);
bool read_model(const Bytes& b, Model* m, std::string* why);
V3 rdv(const uint8_t* p);
Material plain_material(int game, uint16_t tex, bool two_sided, bool see_through = false);

// ---- The data tables (game/rune.pdm), and the cards' pictures (game/menu/card.tex)
struct Tables {
    std::vector<Bytes> parts;      // of the file
    std::vector<Bytes> cards, foes, text;
};
bool read_tables(const Bytes& file, Tables* out);
Bytes write_tables(const Tables& t);
struct Strings { std::vector<Bytes> s; uint16_t second = 1; };
bool read_strings(const Bytes& b, Strings* out);
Bytes write_strings(const Strings& s);
enum { TEXT_CARD = 7, TEXT_FOE = 8, TEXT_NAME = 23, TEXT_ATTACK1 = 17, TEXT_ATTACK2 = 18, TEXT_HELP = 19 };
uint32_t rd32(const uint8_t* p);
uint16_t rd16(const uint8_t* p);
void wr32(uint8_t* p, uint32_t v);
void wr16(uint8_t* p, uint16_t v);
// Fields of a card's record (0x160 bytes)
enum { REC = 0x160, R_ATK1 = 0x2C, R_ATK2 = 0x74, R_MODEL = 0xC0, R_NUMBER = 0xC2, R_HP = 0xC4, R_DEF = 0xC8, R_KIND = 0xDC, R_ELEMENT = 0xDD, R_COST = 0xE2 };

// ---- The disc: an image (.iso, .gcm, .ciso) or an extracted folder
struct Disc {
    struct File { std::string path; uint64_t off; uint32_t len; };
    std::vector<File> files;
    std::string id;
    std::function<bool(uint64_t, uint8_t*, uint32_t)> read_at;   // image
    std::string root;                                              // folder
    std::shared_ptr<void> hold;
    bool open(const std::string& path, std::string* why);
    bool read(const std::string& path, Bytes* out) const;        // "game/ctm/e001.ctm"; case ignored
    bool has(const std::string& path) const;
};
Bytes slurp(const std::string& path);
bool spit(const std::string& path, const Bytes& b);
}  // namespace lk2
