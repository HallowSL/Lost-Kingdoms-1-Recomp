// Custom cards and characters in the game, from the "mods" folder beside it (kit/mod.h).
// Included by each game's glue, which says where its tables are and how it gives a card.
#pragma once
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "disc_files.h"
#include "host_ui.h"
#include "input_script.h"
#include "mod.h"

extern const char* g_memcard_path;
extern std::atomic<uint32_t> g_vi_retrace_count;

namespace custom {
static int s_game;
static std::vector<lk2::Mod> s_mods;
static lk2::Gave s_gave;
static std::vector<std::string> s_names, s_notes;
static std::vector<const char*> s_list;

// Before the settings are read: what's there, and the characters onto the end of the choice.
static void early(int game, host_ui::Choice& c) {
    s_game = game;
    s_mods = lk2::load_folder("mods", game, &s_notes);
    for (int i = 0; i < c.count; i++) s_names.push_back(c.names[i]);
    for (const lk2::Mod& m : s_mods) if (m.character) s_names.push_back(m.name.empty() ? "Custom" : m.name);
    for (const std::string& s : s_names) s_list.push_back(s.c_str());
    c.names = s_list.data(); c.count = (int)s_list.size();
}

// The nth character.
static const lk2::Mod* person(int n) { for (const lk2::Mod& m : s_mods) if (m.character && n-- == 0) return &m; return nullptr; }

// Once the disc is open.
static void install() {
    if (s_mods.empty() && s_notes.empty()) return;
    std::map<std::string, int> slots;   // where each card has been put: a save goes by it
    if (FILE* f = fopen("mods/slots.txt", "r")) { char id[80]; int n; while (fscanf(f, "%79s %d", id, &n) == 2) slots[id] = n; fclose(f); }
    const auto was = slots;
    s_gave = lk2::install(s_game, s_mods, &slots, [](const std::string& p, lk2::Bytes* b) { return disc::read(p, b); }, [](const std::string& p, lk2::Bytes b) { disc::put(p, std::move(b)); });
    if (slots != was) if (FILE* f = fopen("mods/slots.txt", "w")) { for (auto& [k, v] : slots) fprintf(f, "%s %d\n", k.c_str(), v); fclose(f); }
    if (FILE* f = fopen("mods/log.txt", "w")) {
        for (auto& p : s_gave.cards) fprintf(f, "Card: %s (number %d)\n", p.name.c_str(), p.slot);
        for (auto& p : s_gave.people) fprintf(f, "Character: %s\n", p.name.c_str());
        for (auto& n : s_notes) fprintf(f, "Left out: %s\n", n.c_str());
        for (auto& n : s_gave.notes) fprintf(f, "Left out: %s\n", n.c_str());
        fclose(f);
    }
    for (auto& n : s_notes) fprintf(stderr, "[mods] %s\n", n.c_str());
    for (auto& n : s_gave.notes) fprintf(stderr, "[mods] %s\n", n.c_str());
    if (!s_gave.cards.empty() && !g_memcard_path) {
        // Saves with custom cards in them are kept apart, starting from a copy of the player's own.
        std::error_code ec; std::filesystem::create_directories("saves/custom", ec);
        if (!std::filesystem::exists("saves/custom/memcard_a.raw", ec)) std::filesystem::copy_file("saves/memcard_a.raw", "saves/custom/memcard_a.raw", ec);
        g_memcard_path = "saves/custom/memcard_a.raw";
    }
}

// Now and then while playing: the cards the player has never had are given to them. table:
// 20 bytes a card: its record, ..., how many at +10, what's known of it at +16.
static void give(CPU* c, uint32_t table, int cards, void (*fn)(CPU*)) {
    if (static const bool t = getenv("LK_TRACE") != nullptr; t) { static uint32_t w[4]; const uint32_t a = s_game == 1 ? 0x80173B18u : 0x80209260u; uint32_t n[4]; for (int i = 0; i < 4; i++) n[i] = LD32(a + i * 4) & (i == 1 ? 0u : ~0u); if (memcmp(n, w, 16)) { memcpy(w, n, 16); fprintf(stderr, "STATE %u: %08X %08X %08X\n", (unsigned)g_vi_retrace_count.load(), n[0], n[2], n[3]); } }
    if (static const char* t = getenv("LK_TEST_PICK"); t && *t) { unsigned a, v; if (sscanf(t, "%u=%u", &a, &v) == 2 && g_vi_retrace_count >= a) { host_ui::g_choices[s_game == 1 ? 1 : 0].value = (int)v; t = strchr(t, ','); if (t) t++; } }
    if (static const char* t = getenv("LK_TEST_START"); t) { for (const char* q = t; q; q = strchr(q, ',') ? strchr(q, ',') + 1 : nullptr) { unsigned a, v; if (sscanf(q, "%x=%u", &a, &v) == 2 && LD16(a)) ST16(a, v); } }
    static int wait; if (++wait < 30) return; wait = 0;
    bool any = false; for (int i = 1; i < cards && !any; i++) any = (int16_t)LD16(table + i * 20 + 10) > 0;
    if (!any) return;   // no game begun
    input_script_mark();
    if (static const char* t = getenv("LK_TEST_DECK"); t) { for (const char* q = t; q; q = strchr(q, ',') ? strchr(q, ',') + 1 : nullptr) { unsigned a, v; if (sscanf(q, "%x=%u", &a, &v) == 2) ST16(a, v); } t = nullptr; }
    for (const lk2::Placed& p : s_gave.cards) {
        const uint32_t e = table + p.slot * 20;
        if (p.copies <= 0 || LD32(e) < 0x80000000u || LD16(e + 10) || (LD16(e + 16) & 3)) continue;
        const CPU keep = *c;
        c->r[3] = 0; c->r[4] = p.slot; c->r[5] = p.copies; fn(c);
        *c = keep;
    }
}
}  // namespace custom
