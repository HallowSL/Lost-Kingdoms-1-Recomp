// The disc's files as the game sees them. A game's own code can read them, and put others in
// their place or beside them, before the game starts; the disc itself is never written to.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace disc {
extern void (*g_ready)();   // called once the disc is open and before the game sees it
bool read(const std::string& path, std::vector<uint8_t>* out);   // "game/rune.pdm"; case ignored
void put(const std::string& path, std::vector<uint8_t> data);    // replaces, or adds to a folder that is there
extern void (*g_loaded)();  // called once the game's program is in memory
std::vector<std::string> list();
uint32_t entry(const std::string& path);                         // its number in the file table, or 0xFFFFFFFF
// For boot: the file table, with what was put in, or empty if nothing was.
std::vector<uint8_t> table();
}
