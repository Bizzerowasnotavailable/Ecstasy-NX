#include "port.hpp"

#include <algorithm>
#include <atomic>

#include <ps2/os.hpp>
#include <ps2/video.hpp>

#include "launcher.hpp"
#include "mods.hpp"
#include "settings.hpp"

namespace port {
namespace {

std::atomic<int> g_volume{100};
std::atomic<bool> g_holds_speed{false};

}  // namespace

void apply_settings() {
    // bit 0 smooths the edges, bit 1 blends the picture when it is enlarged (ps2/video.hpp)
    ps2::set_video_options((setting("antialiasing", 0) ? 1u : 0u) | (setting("filter", 0) == 1 ? 2u : 0u));
    ps2::set_video_scale(static_cast<std::uint32_t>(std::clamp(setting("upscaling", 1), 1, 3)));
    g_volume = std::clamp(setting("volume", 100), 0, 100);
    g_holds_speed = setting("hold_speed", 1) != 0;
    shape_picture();
}

int volume() { return g_volume.load(std::memory_order_relaxed); }
bool holds_speed() { return g_holds_speed.load(std::memory_order_relaxed); }

bool start(bool window) {
    // PS2_SETTINGS=<file>: another file; a run without a window (tests, recording what the game does) has none unless it asks for one
    std::string file = ps2::os::env("PS2_SETTINGS");
    if (file.empty() && window) file = "settings.ini";
    if (!file.empty()) {
        load_settings(file);
        if (window && ps2::os::env("PS2_LAUNCHER") != "0" && !launcher()) return false;
        // the graphics start with this one, and keys.ini would fill it with what the last run ended with
        if (ps2::os::env("PS2_SCALE").empty()) ps2::os::set_env("PS2_SCALE", std::to_string(std::clamp(setting("upscaling", 1), 1, 3)));
    }
    if (load_mods() || !file.empty()) watch_game();
    return true;
}

}  // namespace port
