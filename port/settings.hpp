// settings.ini next to the .nro: the port's own settings, and the ones of the game's options menu.
//
// On the PS2 the game keeps its options only inside a save game, so they were gone whenever it was closed without saving. Here they are
// written to the file as soon as the player changes one, and put back wherever the game itself sets them to something else.
#pragma once

#include <string>

namespace port {

// Reads the file (none: everything stays as the game and the port have it).
void load_settings(const std::string &file);
// Writes it when something changed since.
void save_settings();

// A value by its name; `usual` when the file does not hold it. The game's settings go by the names in kGame (settings.cpp).
int setting(const std::string &name, int usual);
void set_setting(const std::string &name, int value);

std::string trimmed(const std::string &s);

// The game's settings as the file has them into the running game, at its next picture. Any thread may ask for it.
void put_settings_into_game();

// The picture on the screen as wide as the game draws it now, unless the player wants it otherwise.
void shape_picture();

// Gives the runtime its hooks: puts the settings into the game, notices what the player changes in the game's own menu, shows the
// picture as wide as the game draws it, and lets the mods' scripts take their turn.
void watch_game();

}  // namespace port
