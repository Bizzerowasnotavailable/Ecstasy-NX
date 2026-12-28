#pragma once

#include "download.hpp"
#include "ui.hpp"

namespace port {

// The screen before the game: the settings, and the game's start. False: the player wants to leave.
bool launcher();

// The same without a screen, for tests: pressing buttons and drawing.
class Launcher {
public:
    Launcher();
    bool press(unsigned buttons);  // true: something changed
    bool work();                   // does what takes long, once the screen says so; true: something changed
    void draw(ui::Canvas &canvas) const;
    bool starts() const { return starts_; }
    bool leaves() const { return leaves_; }

private:
    void show_mods();
    void later(std::string news, std::function<std::string()> job);

    ui::Book book_;
    std::vector<Offer> offers_;
    std::function<std::string()> job_;  // gives the news about its end
    std::string news_;
    bool starts_ = false, leaves_ = false;
};

}  // namespace port
