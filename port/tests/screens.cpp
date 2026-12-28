// Draws the port's screens into picture files, for a look at them without a console:
//   clang++ -std=c++23 -I.. screens.cpp ../ui.cpp ../pages.cpp ../launcher.cpp ../menu.cpp ../download.cpp -o screens && ./screens <folder>
#include <cassert>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>

#include "download.hpp"
#include "launcher.hpp"
#include "menu.hpp"
#include "port.hpp"
#include "settings.hpp"

namespace port {  // settings without a file
static std::map<std::string, int> g_values;
int setting(const std::string &name, int usual) { return g_values.contains(name) ? g_values[name] : usual; }
void set_setting(const std::string &name, int value) { g_values[name] = value; }
void save_settings() {}
std::string trimmed(const std::string &s) {
    const std::size_t from = s.find_first_not_of(" \r"), to = s.find_last_not_of(" \r");
    return from == std::string::npos ? "" : s.substr(from, to - from + 1);
}
std::vector<Mod> installed_mods() {
    return {{"hello", "mods/hello", "Hello", "1", "somebody", "Says hello."}, {"old-one", "mods/old-one", "An old one", "1", "somebody", "There is a newer one."}};
}
static std::string g_index;
std::string read_whole_file(const std::string &) { return g_index; }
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
    const std::string hash(64, 'a');
    g_index = "# a list\n[hello]\nname = Hello\nversion = 1\nauthor = somebody\nabout = Says hello.\nfile = " + hash + " 12 main.lua\nfile = " + hash + " 5 files/DATA/A.TXT\r\n[old-one]\n" +
              "name = An old one\nversion = 2\nfile = " + hash + " 12 main.lua\n[new-one]\nname = A new one\nversion = 0.1\nauthor = somebody else\nabout = Not here yet.\nfile = " + hash + " 12 main.lua\n";
    const std::vector<Offer> offers = read_index(g_index);
    assert(offers.size() == 3 && offers[0].files.size() == 2 && offers[0].files[1].name == "files/DATA/A.TXT" && offers[0].files[1].size == 5 && offers[1].version == "2");
    // names that lead out of the folder, a broken line: the whole mod is left out
    for (const char *const bad : {"[../x]\nfile = a 1 main.lua", "[x]\nfile = a 1 ../settings.ini", "[x]\nfile = a 1 /a", "[x]\nfile = a 1 sdmc:/a", "[x]\nfile = a 99999999999 a", "[x]\nfile = a"})
        assert(read_index(bad).empty());
    assert(body_of("HTTP/1.1 200 OK\r\nServer: x\r\nContent-Length: 6\r\n\r\na\r\n\r\nb") == "a\r\n\r\nb");
    for (const char *const bad : {"", "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nhi", "HTTP/1.1 200 OK\r\n\r\nhi"}) {
        bool refused = false;
        try {
            body_of(bad);
        } catch (const std::runtime_error &) {
            refused = true;
        }
        assert(refused);
    }
    Launcher launcher;
    Canvas canvas(1280, 720);
    launcher.press(0);
    for (int i = 0; i < 7; ++i) {
        if (i == 6) {  // the list of mods to get
            launcher.press(previous);
            launcher.press(accept);
            launcher.work();
            launcher.press(down);
        }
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
