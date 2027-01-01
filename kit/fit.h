// Putting a model onto one of the games' skeletons, reading .glb/.gltf/.fbx/.obj files, and drawing models.
#pragma once
#include "lk2kit.h"

namespace lk2 {
struct SrcBone { std::string name; int parent = -1; V3 pos; int used = 0; /* corners that hang on it */ };
struct SrcVert { V3 p, n; float u = 0, v = 0; int bone[4] = {-1, -1, -1, -1}; float w[4] = {}; uint32_t colour = 0xFFFFFFFF; };
struct SrcMat { std::string name; int image = -1; bool two_sided = false, see_through = false; float rgba[4] = {1, 1, 1, 1}; };
struct Source {                    // y up, facing +z
    std::vector<SrcBone> bones;
    std::vector<SrcVert> verts;
    std::vector<Triangle> tris;    // mat: in mats
    std::vector<SrcMat> mats;
    std::vector<Image> images;
    std::vector<int> role;         // of each bone, once worked out
};
bool import_model(const std::string& path, Source* out, std::string* why);
Source from_creature(const Creature& c);
bool export_glb(const Creature& c, const std::string& path, std::string* why);

// Parts of a body. Sides are the model's own: L is at +x when it faces +z.
enum Role { HIPS, SPINE, CHEST, NECK, HEAD, L_COLLAR, L_ARM, L_ELBOW, L_HAND, R_COLLAR, R_ARM, R_ELBOW, R_HAND, L_LEG, L_KNEE, L_FOOT, L_TOE, R_LEG, R_KNEE, R_FOOT, R_TOE, ROLES };
extern const char* const role_name[ROLES];
std::vector<SrcBone> plain_bones(const Model& m);               // a skeleton of the game's, to find them in
std::vector<int> find_roles(const std::vector<SrcBone>& bones);   // bone for each role, or -1

struct Fit {
    std::vector<int> map;          // for each source bone, the skeleton's bone (-1: goes with its parent)
    float size = 1, thick = 1;     // on top of what fits by itself
    V3 move; float yaw = 0;        // degrees
    bool own_shape = false;        // keep the model's own proportions as far as the skeleton allows
    int bind = 0;                  // without bones: 0 like the skeleton's own model, 1 to the nearest bone
};
std::vector<int> auto_map(const Source& s, const Creature& rig);
Model fit(const Source& s, const Creature& rig, const Fit& f);
// Which way each bone is turned to lie along the skeleton's, as fit() does it. map: as in Fit. ratio: the skeleton's size beside the bones'.
std::vector<M34> turns(const std::vector<SrcBone>& bones, const std::vector<int>& role, const std::vector<int>& map, const Model& rig, float* ratio);

struct View { float yaw = 0.5f, pitch = 0.15f, zoom = 1; V3 centre; float half = 1000; };   // half: what fits from the centre up
View frame_all(const Model& m);
bool project(const View& v, int w, int h, V3 p, float* x, float* y);   // where a place is in the picture
struct Draw { const Model* m; const std::vector<M34>* pose; const std::vector<Image>* images; /* by material */ int glow = -1; /* a material to point out */ };
int pick_material(const Draw& d, const View& v, int w, int h, float x, float y);   // what is there in the picture, or -1
Image surroundings(float amount);   // what polished things mirror
Image draw(const Draw& d, const View& v, int w, int h, uint32_t back = 0, int samples = 2);
std::vector<Image> material_images(const Model& m, const std::vector<Texture>& tex);
bool save_png(const std::string& path, const Image& im);
bool load_image(const std::string& path, Image* im);
bool load_image(const uint8_t* p, size_t n, Image* im);
Bytes png(const Image& im);
}  // namespace lk2
