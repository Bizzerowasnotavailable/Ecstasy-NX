// The settings as pages, the same ones in the launcher and in the menu over the running game.
#pragma once

#include <string>
#include <vector>

#include "mods.hpp"
#include "ui.hpp"

namespace port {

ui::Page picture_page();
ui::Page game_page(bool running);  // the game's own settings; running: only those that the game takes over at once
ui::Page speed_page(bool running);
ui::Page mods_page();
std::string about_mod(const Mod &mod);

}  // namespace port
