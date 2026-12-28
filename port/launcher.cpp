#include "launcher.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "pages.hpp"
#include "settings.hpp"

#ifdef __SWITCH__
#include <cstring>

#include <switch.h>
#endif

namespace port {

using namespace ui;

Launcher::Launcher() {
    Page play{"Play", {}};
    play.rows.push_back(action("Start the game", "Everything on the other pages is kept in settings.ini and can be changed again in the game: press both sticks (L3 + R3).", [this] { starts_ = true; }));
    play.rows.push_back(action("Leave", "Back to the homebrew menu.", [this] { leaves_ = true; }));
    book_.pages = {play, picture_page(), game_page(false), speed_page(false), {}, {}};
    show_mods();
}

// The last two pages: the mods that are here, and the ones to get
void Launcher::show_mods() {
    const std::vector<Mod> here = installed_mods();
    Page get{"Get mods", {}};
    if (offers_.empty()) {
        get.rows.push_back(action("Look for mods", "Asks github.com/Bizzerowasnotavailable/Ecstasy-NX-Mods what there is. This needs the internet, and the game never does.", [this] {
            later("Asking GitHub ...", [this] {
                offers_ = offered_mods();
                return std::to_string(offers_.size()) + " mods";
            });
        }));
    }
    for (const Offer &o : offers_) {
        const auto old = std::find_if(here.begin(), here.end(), [&o](const Mod &m) { return m.id == o.id; });
        get.rows.push_back(action(o.name, about_mod(o), [this, o] {
            later("Loading " + o.name + " ...", [o] {
                install_mod(o);
                set_setting("mod." + o.id, 1);
                return o.name + " is here and on";
            });
        }));
        get.rows.back().unit = old == here.end() ? "Get" : old->version == o.version ? "Here" : "Update";
    }
    book_.pages[4] = mods_page();
    book_.pages[5] = std::move(get);
}

void Launcher::later(std::string news, std::function<std::string()> job) {
    news_ = std::move(news);
    job_ = std::move(job);
}

bool Launcher::work() {
    if (!job_) return false;
    try {
        news_ = std::exchange(job_, {})();
    } catch (const std::exception &e) {
        news_ = std::string("That did not work: ") + e.what();
    }
    show_mods();
    return true;
}

bool Launcher::press(unsigned buttons) {
    if (buttons & ui::start) starts_ = true;
    if (buttons) news_.clear();
    return book_.press(buttons);
}

namespace {

// What is behind the pages, drawn once
const Canvas &backdrop() {
    static const Canvas drawn = [] {
        Canvas c(1280, 720);
        c.slope(colors::night, colors::dusk);
        for (int i = 0; i < 3; ++i) c.box(930 - i * 26, 396 - i * 26, 300 + i * 52, 300 + i * 52, 150 + i * 26, {255, 150, 120, static_cast<std::uint8_t>(i ? 16 : 40)});
        c.text(64, 92, Size::large, colors::ink, "Ecstasy");
        c.text(64 + text_width(Size::large, "Ecstasy") + 22, 92, Size::small, colors::faint, "GTA Tropical Edition, recompiled for the Switch");
        c.box(40, 122, 1200, 526, 14, colors::panel);
        return c;
    }();
    return drawn;
}

}  // namespace

void Launcher::draw(Canvas &canvas) const {
    canvas = backdrop();
    if (starts_) {  // the last picture of this screen: it stays until the game has its first one
        const char *const text = "The game starts ...";
        canvas.text((1280 - text_width(Size::normal, text)) / 2, 392, Size::normal, colors::ink, text);
        return;
    }
    book_.draw(canvas, 68, 138, 1144, 494);
    const int wide = text_width(Size::small, news_);
    if (wide < 480) draw_hints(canvas, 64, 690, {{"A", "choose"}, {"<>", "change"}, {"L", ""}, {"R", "page"}, {"+", "start the game"}});  // else there is no room beside it
    canvas.text(1216 - wide, 690, Size::small, colors::accent, news_);
}

#ifdef __SWITCH__
bool launcher() {
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    padUpdate(&pad);
    if (!setting("launcher", 1) && !(padGetButtons(&pad) & HidNpadButton_L)) return true;
    Framebuffer screen;
    if (R_FAILED(framebufferCreate(&screen, nwindowGetDefault(), 1280, 720, PIXEL_FORMAT_RGBA_8888, 2))) return true;  // no launcher is no reason not to play
    framebufferMakeLinear(&screen);
    Launcher menu;
    Presses presses;
    Canvas canvas(1280, 720);
    menu.draw(canvas);
    const auto show = [&] {  // waits for the screen: 60 times a second
        u32 stride = 0;
        auto *to = static_cast<u8 *>(framebufferBegin(&screen, &stride));
        for (int y = 0; y < 720; ++y) std::memcpy(to + static_cast<std::size_t>(y) * stride, canvas.pixels() + static_cast<std::size_t>(y) * 1280, 1280 * 4);
        framebufferEnd(&screen);
    };
    bool goes_on = true;
    u64 changed_at = 0;  // a change that is not in the file yet
    while (!menu.starts() && !menu.leaves() && (goes_on = appletMainLoop())) {
        padUpdate(&pad);
        const u64 b = padGetButtons(&pad), now = armTicksToNs(armGetSystemTick()) / 1000000;
        const auto held = [b](u64 any, unsigned button) { return b & any ? button : 0u; };
        const unsigned buttons = held(HidNpadButton_AnyUp, up) | held(HidNpadButton_AnyDown, down) | held(HidNpadButton_AnyLeft, left) | held(HidNpadButton_AnyRight, right) |
                                 held(HidNpadButton_A, accept) | held(HidNpadButton_B, back) | held(HidNpadButton_L | HidNpadButton_ZL, previous) |
                                 held(HidNpadButton_R | HidNpadButton_ZR, next) | held(HidNpadButton_Plus, ui::start);
        if (menu.press(presses.take(buttons, now))) {
            menu.draw(canvas);
            changed_at = now;
        } else if (changed_at && now - changed_at > 1000) {
            save_settings();
            changed_at = 0;
        }
        show();
        // shortcut: the screen stands still while it loads (small files, 20 s without data end it); a thread when mods get large
        if (menu.work()) {
            menu.draw(canvas);
            changed_at = now;
        }
    }
    if (menu.starts()) menu.draw(canvas);
    for (int i = 0; i < 6; ++i) show();  // an emulator may show a picture only once the next ones are there
    svcSleepThread(100000000);
    // Only the screen is given back, not the pictures' memory (framebufferClose): the pages stay marked as the graphics chip's in Eden, and whatever got them next did not
    // work, the stack of the sound thread (0xD401) or the renderer's own memory. It is 11 MB, once.
    nwindowReleaseBuffers(screen.win);
    save_settings();
    return goes_on && !menu.leaves();
}
#else
bool launcher() { return true; }  // a PC has settings.ini and an editor
#endif

}  // namespace port
