// Whose copy of the game this runs on. Nothing of the game comes with the app: it looks for the
// player's own disc around itself, asks for it if there is none, and says what is wrong with one
// that will not do. A picked one is remembered in saves/disc.txt.
#include "pick.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>
#include "platform.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#endif
namespace fs = std::filesystem;

// Set in pick.h: GCN_DOL_SHA1, what the game is called and
// one of its own files that an extracted disc has to have.
#define GAME PICK_GAME
[[maybe_unused]] static const char* kTitle = GAME;
static const char* kRemembered = "saves/disc.txt";

// ---- the program's fingerprint ----
static std::string sha1(const std::vector<uint8_t>& in) {
    std::vector<uint8_t> m = in;
    const uint64_t bits = (uint64_t)in.size() * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; i--) m.push_back((uint8_t)(bits >> (i * 8)));
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    auto rol = [](uint32_t v, int n) { return v << n | v >> (32 - n); };
    for (size_t p = 0; p < m.size(); p += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)m[p + i * 4] << 24 | (uint32_t)m[p + i * 4 + 1] << 16 | (uint32_t)m[p + i * 4 + 2] << 8 | m[p + i * 4 + 3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
            const uint32_t k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
            const uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    char s[48];
    snprintf(s, sizeof s, "%08x%08x%08x%08x%08x", h[0], h[1], h[2], h[3], h[4]);
    return s;
}
static uint32_t be(const uint8_t* q) { return (uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3]; }

// ---- one candidate ----
// An image, plain or CISO.
struct Image {
    PlatFile* f = nullptr;
    uint32_t block = 0;
    std::vector<int32_t> map;
    ~Image() { plat_close(f); }
    bool at(uint64_t off, uint8_t* p, uint32_t len) {
        if (!block) return plat_read_at(f, off, p, len);
        while (len) {
            const uint64_t b = off / block;
            const uint32_t o = (uint32_t)(off % block), n = std::min(len, block - o);
            const int32_t s = b < map.size() ? map[(size_t)b] : -1;
            if (s < 0) memset(p, 0, n);
            else if (!plat_read_at(f, 0x8000 + (uint64_t)s * block + o, p, n)) return false;
            p += n; off += n; len -= n;
        }
        return true;
    }
};
static std::string wrong_game(const uint8_t* id) {
    std::string s;
    for (int i = 0; i < 6; i++) s += id[i] >= 32 && id[i] < 127 ? (char)id[i] : '?';
    if (s.compare(0, 3, GCN_DISC_ID, 3) == 0) return "That is " GAME ", but the version for another region (" + s + "). This only works with the US version, " GCN_DISC_ID ".";
    if (s.compare(0, 3, "GRN") == 0) return "That is the first Lost Kingdoms. This is for " GAME ".";
    if (s.compare(0, 3, "GR2") == 0) return "That is Lost Kingdoms II. This is for the first " GAME ".";
    return "That is a different game (" + s + "). This needs " GAME ", the US version, " GCN_DISC_ID ".";
}
static const char* kChanged = "That is " GAME ", but its program is not the original US one. A patched, translated or otherwise changed copy will not work.";

// What is wrong with it, or nothing. *quiet: it is not a disc at all, or of another game.
static std::string check(const fs::path& p, bool* quiet) {
    std::error_code ec;
    *quiet = true;
    std::vector<uint8_t> dol(GCN_DOL_SIZE);
    if (fs::is_directory(p, ec)) {
        uint8_t id[6] = {};
        FILE* f = fopen((p / "sys" / "boot.bin").string().c_str(), "rb");
        if (!f) return "That folder is not an extracted GameCube disc: there is no sys\\boot.bin in it.";
        const bool got = fread(id, 1, 6, f) == 6;
        fclose(f);
        if (!got || memcmp(id, GCN_DISC_ID, 6)) return wrong_game(id);
        *quiet = false;
        for (const char* need : {"sys/fst.bin", "sys/bi2.bin", "sys/apploader.img", "sys/main.dol", PICK_FILES})
            if (!fs::exists(p / need, ec)) return "That copy of " GAME " is incomplete: " + std::string(need) + " is missing. Extract the whole disc, with its files and sys folders side by side.";
        if (fs::file_size(p / "sys" / "main.dol", ec) != GCN_DOL_SIZE) return kChanged;
        f = fopen((p / "sys" / "main.dol").string().c_str(), "rb");
        const bool all = f && fread(dol.data(), 1, dol.size(), f) == dol.size();
        if (f) fclose(f);
        if (!all) return "sys\\main.dol could not be read.";
        return sha1(dol) == GCN_DOL_SHA1 ? "" : kChanged;
    }
    Image im;
    im.f = plat_open_read(p.string().c_str());
    if (!im.f) return "That file could not be opened.";
    const uint64_t size = fs::file_size(p, ec);
    std::vector<uint8_t> h(0x8000);
    if (size < h.size() || !plat_read_at(im.f, 0, h.data(), (uint32_t)h.size())) return "That is not a GameCube disc image.";
    if (!memcmp(h.data(), "RVZ\1", 4) || !memcmp(h.data(), "WIA\1", 4) || !memcmp(h.data(), "\x01\xC0\x0B\xB1", 4)) {
        *quiet = false;
        return "That is a compressed image (RVZ, WIA or GCZ), which this cannot read. In Dolphin, right-click the game, choose Convert File, and convert it to ISO.";
    }
    if (!memcmp(h.data(), "PK\3\4", 4) || !memcmp(h.data(), "7z\xBC\xAF", 4) || !memcmp(h.data(), "Rar!", 4)) return "That is an archive. Unpack it first, then choose the disc image that was in it.";
    if (!memcmp(h.data(), "CISO", 4)) {
        im.block = (uint32_t)h[4] | (uint32_t)h[5] << 8 | (uint32_t)h[6] << 16 | (uint32_t)h[7] << 24;
        if (im.block < 0x8000) return "That CISO image is damaged.";
        im.map.assign(h.size() - 8, -1);
        int32_t n = 0;
        for (size_t i = 0; i < im.map.size(); i++) if (h[8 + i] == 1) im.map[i] = n++;
        if (!im.at(0, h.data(), (uint32_t)h.size())) return "That CISO image is damaged.";
    }
    if (be(&h[0x1C]) != 0xC2339F3D) return "That is not a GameCube disc image.";
    if (memcmp(h.data(), GCN_DISC_ID, 6)) return wrong_game(h.data());
    *quiet = false;
    // The file table's last file has to be there, or it was cut short on its way.
    std::vector<uint8_t> fst(be(&h[0x428]));
    uint64_t end = 0;
    if (fst.size() >= 12 && fst.size() < (4u << 20) && im.at(be(&h[0x424]), fst.data(), (uint32_t)fst.size())) {
        const uint32_t n = be(&fst[8]);
        for (uint32_t i = 1; i < n && (uint64_t)(i + 1) * 12 <= fst.size(); i++) if (!fst[i * 12]) end = std::max(end, (uint64_t)be(&fst[i * 12 + 4]) + be(&fst[i * 12 + 8]));
    }
    if (!end) return "That copy of " GAME " is damaged: its list of files could not be read.";
    if (!im.block && end > size) return "That copy of " GAME " is incomplete: the image ends before the game does.";
    if (!im.at(be(&h[0x420]), dol.data(), (uint32_t)dol.size())) return "That copy of " GAME " is incomplete.";
    return sha1(dol) == GCN_DOL_SHA1 ? "" : kChanged;
}

// ---- looking and asking ----
static bool is_image(const fs::path& p) {
    std::string e = p.extension().string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return (char)tolower(c); });
    return e == ".iso" || e == ".gcm" || e == ".ciso";
}
static std::string look_in(const fs::path& dir) {
    std::error_code ec;
    bool q;
    if (fs::exists(dir / "sys" / "boot.bin", ec) && check(dir, &q).empty()) return dir.string();
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const fs::path p = it->path();
        std::error_code e;
        const bool folder = it->is_directory(e);
        if (folder ? fs::exists(p / "sys" / "boot.bin", e) : is_image(p)) if (check(p, &q).empty()) return p.string();
    }
    return {};
}
static std::string find() {
    std::error_code ec;
    const fs::path here = fs::current_path(ec);
    if (std::string s = look_in(here / "rom"); !s.empty()) return s;
    fs::path d = here;
    for (int up = 0; up < 3 && !d.empty(); up++, d = d.parent_path()) if (std::string s = look_in(d); !s.empty()) return s;
    return {};
}

#ifdef _WIN32
static std::wstring wide(const std::string& s) {
    std::wstring w((size_t)MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size());
    return w;
}
static bool ask(const std::string& text) {
    return MessageBoxW(nullptr, wide(text + "\n\nPress OK to choose your disc: an .iso, .gcm or .ciso image, or main.dol in the sys folder of an extracted disc.").c_str(),
                       wide(kTitle).c_str(), MB_OKCANCEL | MB_ICONINFORMATION | MB_SETFOREGROUND) == IDOK;
}
static fs::path choose() {
    static wchar_t name[32768];
    name[0] = 0;
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.lpstrFilter = L"GameCube disc (*.iso, *.gcm, *.ciso, main.dol)\0*.iso;*.gcm;*.ciso;main.dol;boot.bin\0All files\0*.*\0";
    o.lpstrFile = name;
    o.nMaxFile = 32768;
    o.lpstrTitle = L"Choose your copy of " PICK_GAME " (US)";
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetOpenFileNameW(&o)) return {};
    return fs::path(name);
}
void app_alert(const char* text) {
    static bool once;
    if (once) return;
    once = true;
    const std::string hint = strstr(text, "GL") ? "\n\nIt could not use the graphics card. Updating the graphics driver usually puts that right." : "";
    MessageBoxW(nullptr, wide(std::string("Something went wrong and the game has to close.\n\n") + text + hint + "\n\nThe details are in saves\\log.txt.").c_str(), wide(kTitle).c_str(), MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
}
// Its own folder is where it keeps its saves, wherever it was started from; and with no console
// what it has to say goes to a file.
void app_settle(int argc, char** argv) {
    static wchar_t self[32768];
    if (GetModuleFileNameW(nullptr, self, 32768)) {
        static std::string kept[8];
        std::error_code ec;
        int n = 0;
        for (int i = 1; i < argc && n < 7; i++) if (argv[i][0] != '-') { kept[n] = fs::absolute(argv[i], ec).string(); argv[i] = kept[n++].data(); }
        kept[7] = fs::path(self).string();
        argv[0] = kept[7].data();
        fs::current_path(fs::path(self).parent_path(), ec);
    }
    const HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (!h || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN) {
        plat_make_dirs("saves");
        if (freopen("saves/log.txt", "w", stderr)) setvbuf(stderr, nullptr, _IONBF, 0);
    }
}
#else
static bool ask(const std::string& text) { fprintf(stderr, "%s\n", text.c_str()); return false; }
static fs::path choose() { return {}; }
void app_alert(const char*) {}
void app_settle(int, char**) {}
#endif

// The disc to run on: the one given, the one picked before, one lying about, or one asked for.
std::string app_disc(const char* given, bool may_ask) {
    bool q;
    std::string say = "This needs your own copy of " GAME " for the GameCube, the US version. The disc's files do not come with it.";
    if (given && *given) {
        const std::string why = check(given, &q);
        if (why.empty()) return given;
        say = why;
    } else {
        if (FILE* f = fopen(kRemembered, "rb")) {
            char line[4096] = {};
            const size_t n = fread(line, 1, sizeof line - 1, f);
            fclose(f);
            std::string p(line, n);
            while (!p.empty() && (p.back() == '\n' || p.back() == '\r')) p.pop_back();
            if (!p.empty()) {
                const std::string why = check(p, &q);
                if (why.empty()) return p;
                std::error_code ec;
                if (!fs::exists(p, ec)) say = "Your copy of " GAME " is no longer where it was:\n" + p;
                else say = why;
            }
        }
        if (std::string s = find(); !s.empty()) return s;
    }
    if (!may_ask) { fprintf(stderr, "%s\n", say.c_str()); return {}; }
    while (ask(say)) {
        fs::path p = choose();
        if (p.empty()) { say = "No disc was chosen."; continue; }
        // A file of an extracted disc stands for all of it.
        if (std::string n = p.filename().string(); n == "main.dol" || n == "boot.bin") if (p.parent_path().filename() == "sys") p = p.parent_path().parent_path();
        say = check(p, &q);
        if (!say.empty()) continue;
        plat_make_dirs("saves");
        if (FILE* f = fopen(kRemembered, "wb")) { fprintf(f, "%s\n", p.string().c_str()); fclose(f); }
        return p.string();
    }
    return {};
}
