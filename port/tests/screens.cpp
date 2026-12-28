// Draws the port's screens into picture files, for a look at them without a console:
//   clang++ -std=c++23 -I.. screens.cpp ../ui.cpp ../pages.cpp ../launcher.cpp ../menu.cpp -o screens && ./screens <folder>
#include <cstdio>
#include <map>
#include <string>

#include "launcher.hpp"
#include "menu.hpp"
#include "port.hpp"
#include "settings.hpp"

namespace port {  // settings without a file
static std::map<std::string, int> g_values;
int setting(const std::string &name, int usual) { return g_values.contains(name) ? g_values[name] : usual; }
void set_setting(const std::string &name, int value) { g_values[name] = value; }
void save_settings() {}
void apply_settings() {}
void put_settings_into_game() {}
}  // namespace port

static void write(const std::string &file, const std::uint32_t *rgba, int w, int h) {
    std::FILE *f = std::fopen(file.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; ++i) {
        const unsigned char p[3] = {static_cast<unsigned char>(rgba[i]), static_cast<unsigned char>(rgba[i] >> 8), static_cast<unsigned char>(rgba[i] >> 16)};
        std::fwrite(p, 1, 3, f);
    }
    std::fclose(f);
}

int main(int argc, char **argv) {
    using namespace port;
    using namespace port::ui;
    const std::string to = argc > 1 ? std::string(argv[1]) + "/" : std::string();
    Launcher launcher;
    Canvas canvas(1280, 720);
    launcher.press(0);
    for (int i = 0; i < 5; ++i) {
        launcher.draw(canvas);
        write(to + "launcher" + std::to_string(i) + ".ppm", canvas.pixels(), 1280, 720);
        launcher.press(next);
        launcher.press(down);
        if (i == 0) launcher.press(accept);  // the second setting of the picture page
    }
    bool changed = false;
    menu_speed(59.94, 30.0);
    set_setting("show_speed", 1);
    Panel p = menu_panel(0, changed);
    write(to + "speed.ppm", p.rgba, p.width, p.height);
    menu_news("Saved", 0);
    p = menu_panel(0, changed);
    write(to + "news.ppm", p.rgba, p.width, p.height);
    open_menu();
    std::uint64_t now = 0;
    const auto tap = [&](unsigned b) { menu_buttons(b, now += 20), menu_buttons(0, now += 20); };
    tap(0);
    for (int i = 0; i < 4; ++i) {
        p = menu_panel(now, changed);
        write(to + "menu" + std::to_string(i) + ".ppm", p.rgba, p.width, p.height);
        tap(next);
        tap(down);
        tap(right);
    }
    std::printf("%s\n", changed ? "drawn" : "nothing changed");
    return 0;
}
