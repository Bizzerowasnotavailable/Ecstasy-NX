#include "settings.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <vector>

#include <ps2/memory.hpp>
#include <ps2/os.hpp>
#include <ps2/system.hpp>

#include "mods.hpp"

namespace port {
namespace {

// One of the game's own settings.
struct GameSetting {
    const char *name;
    std::uint32_t address;  // in the PS2's main memory
    std::uint8_t bytes;
    std::int32_t least, most, usual;  // the limits the game's menu keeps to, and what it starts with
};

// What the game writes into its save games out of its options menu (the code at 00407F60; 00407000 reads it back). Each one was found by
// switching it in the pause menu and comparing the PS2's memory before and after; the limits are those of the menu's code (002607F0 to
// 00260910, 00263298 to 002634D0). Left out are the radio station, which the menu takes from the car, and the language, which the game takes
// from the console.
constexpr GameSetting kGame[] = {
    {"widescreen", 0x004B0A3Cu, 1, 0, 1, 0},
    {"brightness", 0x004ACE08u, 4, 0, 384, 256},
    {"trails", 0x004AEE0Cu, 1, 0, 1, 1},
    {"subtitles", 0x004B0A38u, 1, 0, 1, 0},
    {"radar", 0x004B0A50u, 4, 0, 2, 0},
    {"hud", 0x004ACE20u, 1, 0, 1, 1},
    {"map_legend", 0x004ACE04u, 1, 0, 1, 1},
    {"screen_x", 0x004ACDECu, 4, 432, 912, 638},
    {"screen_y", 0x004ACDF0u, 4, 0, 124, 50},
    {"music_volume", 0x004ACE00u, 4, 0, 127, 102},
    {"effects_volume", 0x004ACDFCu, 4, 0, 127, 102},
    {"controller_setup", 0x005C03EAu, 2, 0, 3, 0},
    {"vibration", 0x004B0A4Cu, 1, 0, 1, 0},
    {"look_not_inverted", 0x004B0B3Cu, 1, 0, 1, 0},
};
constexpr std::size_t kCount = std::size(kGame);

// Where the game itself sets them. The translated program calls probe() in front of these instructions (config/probes.txt).
constexpr std::uint32_t kStarted = 0x00273EE4u;  // main() has set up the controllers; nothing has used a setting yet
constexpr std::uint32_t kNewGame = 0x00260C80u;  // a new game has just set both volumes back
constexpr std::uint32_t kLoading = 0x00407168u;  // a save game is about to bring its own along ...
constexpr std::uint32_t kLoaded = 0x0040752Cu;   // ... and has; the game goes on to use them

std::mutex g_lock;
std::string g_file;
std::vector<std::pair<std::string, std::string>> g_lines;  // as they stand in the file; comments have an empty name
bool g_changed = false;

std::string *find(const std::string &name) {
    for (auto &[n, v] : g_lines)
        if (n == name) return &v;
    return nullptr;
}

std::int32_t read(const GameSetting &s) {
    const std::uint8_t *p = ps2::g_ram + s.address;
    std::uint32_t v = 0;
    for (unsigned i = 0; i < s.bytes; ++i) v |= std::uint32_t{p[i]} << (8 * i);
    return static_cast<std::int32_t>(v);
}

void write(const GameSetting &s, std::int32_t value) {
    std::uint8_t *p = ps2::g_ram + s.address;
    for (unsigned i = 0; i < s.bytes; ++i) p[i] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) >> (8 * i));
}

bool allowed(const GameSetting &s, std::int32_t value) { return value >= s.least && value <= s.most; }

// Only the emulation thread touches these.
std::array<std::int32_t, kCount> g_seen{};
bool g_watching = false;  // the game runs, and its settings are the player's
int g_quiet = -1;         // pictures since the last change, -1: nothing to write
std::atomic<bool> g_put{false};  // the menu changed one of them

void put_back(const char *why) {
    int done = 0;
    for (std::size_t i = 0; i < kCount; ++i) {
        const GameSetting &s = kGame[i];
        const std::int32_t value = setting(s.name, s.least - 1);
        if (allowed(s, value) && value != read(s)) {
            write(s, value);
            ++done;
        }
        g_seen[i] = read(s);
    }
    g_watching = true;
    std::fprintf(stderr, "[settings] %s: %d of the player's settings put into the game\n", why, done);
}

void at_probe(std::uint32_t pc) {
    if (script_probe(pc)) return;
    if (pc == kStarted) put_back("the game starts");
    else if (pc == kNewGame) put_back("a new game");
    else if (pc == kLoading) g_watching = false;
    else if (pc == kLoaded) put_back("a save game was loaded");
    if (pc == kNewGame || pc == kLoaded) restart_scripts();
}

// Once a picture
void look() {
    static const bool from_state = !ps2::g_options.load_state_path.empty();
    static std::uint64_t last = 0;
    const std::uint64_t picture = ps2::frame_count();
    if (g_watching && picture != last + 1) {  // its memory has the settings of back then, and other people in other places
        put_back("a quick save was loaded");
        restart_scripts();
    }
    last = picture;
    if (from_state && !g_watching) {  // a run from a saved state never passes the start: its memory holds the settings already
        for (std::size_t i = 0; i < kCount; ++i) g_seen[i] = read(kGame[i]);
        g_watching = true;
    }
    if (g_put.load(std::memory_order_relaxed) && g_watching) {
        g_put.store(false, std::memory_order_relaxed);
        put_back("the menu");
    }
    if (g_watching) {
        for (std::size_t i = 0; i < kCount; ++i) {
            const GameSetting &s = kGame[i];
            const std::int32_t value = read(s);
            if (value == g_seen[i]) continue;
            // the screen position starts as -9999, "not chosen", and gets its usual value from the game when the pause menu opens
            const bool chosen = allowed(s, g_seen[i]) && allowed(s, value);
            g_seen[i] = value;
            if (!chosen) continue;
            std::fprintf(stderr, "[settings] %s is %d now\n", s.name, value);
            set_setting(s.name, value);
            g_quiet = 0;
        }
        if (g_quiet >= 0 && ++g_quiet == 20) {  // a slider goes through many values
            save_settings();
            g_quiet = -1;
        }
    }
    shape_picture();
}

}  // namespace

std::string trimmed(const std::string &s) {
    const std::size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

void load_settings(const std::string &file) {
    const std::lock_guard hold(g_lock);
    g_file = file;
    g_lines.clear();
    g_changed = false;
    ps2::os::finish_replace(file);
    std::FILE *f = ps2::os::open(file, "rb");
    if (!f) return;
    char line[512];
    while (std::fgets(line, sizeof line, f)) {
        const std::string text = trimmed(line);
        const std::size_t eq = text.find('=');
        if (text.empty() || text[0] == '#' || eq == std::string::npos) g_lines.emplace_back("", text);
        else g_lines.emplace_back(trimmed(text.substr(0, eq)), trimmed(text.substr(eq + 1)));
    }
    std::fclose(f);
    while (!g_lines.empty() && g_lines.back().first.empty() && g_lines.back().second.empty()) g_lines.pop_back();
}

void save_settings() {
    const std::lock_guard hold(g_lock);
    if (!g_changed || g_file.empty()) return;
    std::string text;
    if (g_lines.empty() || !g_lines[0].first.empty()) text = "# Ecstasy-NX: the settings of the game's own menu and of the port\n";
    for (const auto &[name, value] : g_lines) text += (name.empty() ? value : name + " = " + value) + "\n";
    std::string why;
    if (ps2::os::replace_file(g_file, text.data(), text.size(), &why)) g_changed = false;
    else std::fprintf(stderr, "[settings] %s\n", why.c_str());
}

void set_setting(const std::string &name, int number) {
    const std::string value = std::to_string(number);
    const std::lock_guard hold(g_lock);
    if (std::string *v = find(name)) {
        if (*v == value) return;
        *v = value;
    } else {
        g_lines.emplace_back(name, value);
    }
    g_changed = true;
}

int setting(const std::string &name, int usual) {
    const std::lock_guard hold(g_lock);
    const std::string *v = find(name);
    if (!v) return usual;
    char *end = nullptr;
    const long number = std::strtol(v->c_str(), &end, 10);
    return end == v->c_str() ? usual : static_cast<int>(number);
}

void shape_picture() {
    const int shape = setting("picture", 0);
    const bool wide = shape == 0 ? read(kGame[0]) != 0 : shape == 1;
    if (wide != ps2::widescreen_wanted()) ps2::set_widescreen(wide);
}

void put_settings_into_game() { g_put.store(true, std::memory_order_relaxed); }

void watch_game() {
    ps2::g_options.on_probe = at_probe;
    ps2::g_options.on_picture = look;
}

}  // namespace port
