// Mods: folders in mods/ next to the program. A mod can bring files that take the place of the disc's, a data.lua that changes files and texts
// before the game starts, and a main.lua that runs with the game (script.cpp).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace port {

struct Mod {
    std::string id, path;  // the folder's name, and the way to it
    std::string name, version, author, about;  // from mod.ini
};

// The mods in mods/, by folder name; and those that the player has switched on (or that PS2_MODS names: folders, with a ; between them).
std::vector<Mod> installed_mods();
std::vector<Mod> chosen_mods();
// Loads the chosen mods: their files take their places when the disc is opened, their scripts start with the game.
bool load_mods();  // false: there are none

// The game's files as the mods before this one left them. A path is one of the disc ("DATA/HANDLING.CFG") or goes on into an archive
// ("MODELS/GTA3.IMG/INFERNUS.DFF"). A failure throws std::runtime_error with the reason.
std::string read_game_file(const std::string &path);
void write_game_file(const std::string &path, std::string_view data);
void set_game_text(const std::string &key, const std::string &text);
// shortcut: letters outside ASCII become '?', a table of the game's font would give it the accented ones
std::u16string game_letters(std::string_view s);

std::string read_whole_file(const std::string &path);  // of the player's; throws

// script.cpp
void run_data_script(const Mod &mod);                 // data.lua; an error is written to the log
void start_scripts(const std::vector<Mod> &mods);     // main.lua of these, as soon as the game can take their commands
void restart_scripts();                               // another game was started or loaded
bool script_probe(std::uint32_t pc);                  // the game is at one of the places of its script engine
void mod_trouble(const Mod &mod, const char *what);   // into the log, and on the screen once the game can show it

}  // namespace port
