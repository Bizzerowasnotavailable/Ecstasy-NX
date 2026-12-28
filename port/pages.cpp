#include "pages.hpp"

#include <algorithm>
#include <dirent.h>
#include <sys/stat.h>

#include "port.hpp"
#include "settings.hpp"

namespace port {

using namespace ui;

Page picture_page() {
    Page p{"Picture", {}};
    p.rows.push_back(toggle("Anti-aliasing", "antialiasing", 0, "Smooths the stair steps along edges.", apply_settings));
    p.rows.push_back(choice("Upscaling", "upscaling", 1, 1, {"Off", "2x", "3x"},
                            "Draws the game at two or three times the PS2's resolution, from its next picture on. The higher it is, the more the graphics chip has to do.", apply_settings));
    p.rows.push_back(choice("Filter", "filter", 0, 0, {"Crisp", "Soft"}, "How the picture is enlarged to the screen: with hard pixels, or blended like on a TV.", apply_settings));
    p.rows.push_back(choice("Picture shape", "picture", 0, 0, {"As the game", "Always 16:9", "Always 4:3"},
                            "As the game: the whole screen when the game's wide screen option is on, 4:3 when it is off.", apply_settings));
    p.rows.push_back(toggle("Show speed", "show_speed", 0, "The game's speed and its pictures a second in the corner of the screen.", apply_settings));
    return p;
}

Page game_page(bool running) {
    Page p{"Game", {}};
    const auto put = [running] { return running ? std::function<void()>(put_settings_into_game) : std::function<void()>(); };
    const char *const same = "The same as in the game's own menu.";
    p.rows.push_back(toggle("Wide screen", "widescreen", 0, "The game draws for a 16:9 screen, and the picture fills all of it.", put()));
    p.rows.push_back(percent("Brightness", "brightness", 256, 0, 384, 16, 256, same, put()));
    p.rows.push_back(toggle("Trails", "trails", 1, "The blurred light behind everything that moves. Off gives a clearer picture.", put()));
    p.rows.push_back(toggle("Subtitles", "subtitles", 0, same, put()));
    p.rows.push_back(choice("Radar", "radar", 0, 0, {"Map and blips", "Blips only", "Off"}, same, put()));
    p.rows.push_back(toggle("HUD", "hud", 1, "Health, money, time and weapon on the screen.", put()));
    if (!running) {  // the game reads these when it starts, not while it runs
        p.rows.push_back(percent("Music volume", "music_volume", 102, 0, 127, 6, 127, same));
        p.rows.push_back(percent("Effects volume", "effects_volume", 102, 0, 127, 6, 127, same));
        p.rows.push_back(toggle("Vibration", "vibration", 0, same));
    }
    return p;
}

Page speed_page(bool running) {
    Page p{"Speed and sound", {}};
    p.rows.push_back(toggle("Hold full speed", "hold_speed", 1,
                            "Where a place is too much for this machine, the game draws fewer pictures instead of running in slow motion. It never runs faster than on the PS2.", apply_settings));
    p.rows.push_back(number("Volume", "volume", 100, 0, 100, 5, " %", "Everything the game plays.", apply_settings));
    p.rows.push_back(toggle("Launcher", "launcher", 1,
                            running ? "The screen with these settings before the game starts." : "Show this screen first. When it is off, hold L while the program starts, or switch it on again in the menu (L3 + R3)."));
    return p;
}

std::vector<std::string> mod_folders() {
    std::vector<std::string> found;
    if (DIR *d = opendir("mods")) {
        while (const dirent *e = readdir(d)) {
            const std::string name = e->d_name;
            struct stat what{};
            if (name[0] != '.' && stat(("mods/" + name).c_str(), &what) == 0 && S_ISDIR(what.st_mode)) found.push_back(name);
        }
        closedir(d);
    }
    std::sort(found.begin(), found.end());
    return found;
}

Page mods_page() {
    Page p{"Mods", {}};
    const std::vector<std::string> mods = mod_folders();
    for (const std::string &m : mods) p.rows.push_back(toggle(m, "mod." + m, 0, "Remembered for the version that can load mods."));
    p.rows.push_back(note(mods.empty() ? "No mods yet. This version cannot load any; folders in \"mods\" next to the program will be listed here."
                                       : "This version cannot load mods yet. What you switch on here is remembered."));
    return p;
}

}  // namespace port
