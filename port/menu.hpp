// What lies over the running game: the menu that L3 and R3 together open, a line of news, and the speed. The window's thread calls all of
// this; the game stands still while the menu is open (host/window.cpp).
#pragma once

#include <cstdint>
#include <string>

namespace port {

struct Panel {
    const std::uint32_t *rgba = nullptr;  // none: nothing over the picture
    int width = 0, height = 0, x = 0, y = 0;
};

enum class Wish { none, resume, quick_save, quick_load, quit };

bool menu_is_open();
void open_menu();
void close_menu();
// The buttons held now (ui::Button). The answer is what the player chose and the runner has to do.
Wish menu_buttons(unsigned held, std::uint64_t milliseconds);
void menu_news(const std::string &text, std::uint64_t milliseconds);  // shown for a few seconds
void menu_speed(double pictures, double shown);                       // once a second: picture periods the game ran, and how many of them brought a new picture
// The panel of now; `changed` says whether it is another one than at the call before.
Panel menu_panel(std::uint64_t milliseconds, bool &changed);

}  // namespace port
