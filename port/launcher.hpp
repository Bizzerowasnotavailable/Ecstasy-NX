#pragma once

#include "ui.hpp"

namespace port {

// The screen before the game: the settings, and the game's start. False: the player wants to leave.
bool launcher();

// The same without a screen, for tests: pressing buttons and drawing.
class Launcher {
public:
    Launcher();
    bool press(unsigned buttons);  // true: something changed
    void draw(ui::Canvas &canvas) const;
    bool starts() const { return starts_; }
    bool leaves() const { return leaves_; }

private:
    ui::Book book_;
    bool starts_ = false, leaves_ = false;
};

}  // namespace port
