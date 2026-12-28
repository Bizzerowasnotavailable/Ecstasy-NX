// What ps22switch's runner (host/main.cpp) calls of this port.
#pragma once

namespace port {

// After the command line was read and before the window opens: the settings file, and with a window the launcher.
// False: the player left the launcher without starting the game.
bool start(bool window);

// The port's own settings into effect: the picture's look, the volume, the speed. After each change, on any thread.
void apply_settings();
int volume();         // 0 to 100
bool holds_speed();  // where the host is too slow the game drops pictures instead of running in slow motion

}  // namespace port
