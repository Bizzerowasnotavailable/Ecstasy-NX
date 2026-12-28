#include "menu.hpp"

#include <cstdio>

#include "pages.hpp"
#include "port.hpp"
#include "settings.hpp"

namespace port {

using namespace ui;

namespace {

constexpr int kWide = 860, kHigh = 480;

Canvas g_menu(kWide, kHigh), g_line(560, 44), g_corner(196, 34);
Book g_book;
Presses g_presses;
bool g_open = false, g_changed = true;
Wish g_wish = Wish::none;
std::string g_news, g_speed;
std::uint64_t g_news_until = 0;

void draw_menu() {
    g_menu.slope(colors::night, {52, 24, 66});
    g_menu.fill(0, 0, kWide, 3, colors::accent);
    g_menu.text(28, 44, Size::normal, colors::ink, "Ecstasy");
    const char *const how = "the game waits";
    g_menu.text(kWide - 28 - text_width(Size::small, how), 42, Size::small, colors::faint, how);
    g_book.draw(g_menu, 28, 58, kWide - 56, kHigh - 58 - 52);
    draw_hints(g_menu, 28, kHigh - 18, {{"A", "choose"}, {"<>", "change"}, {"L", ""}, {"R", "page"}, {"B", "back to the game"}});
}

}  // namespace

bool menu_is_open() { return g_open; }

void open_menu() {
    if (g_open) return;
    Page first{"Menu", {}};
    first.rows.push_back(action("Back to the game", "", [] { g_wish = Wish::resume; }));
    first.rows.push_back(action("Quick save", "Keeps this very moment, besides the game's own save games.", [] { g_wish = Wish::quick_save; }));
    first.rows.push_back(action("Quick load", "Back to the last quick save. What happened since is lost.", [] { g_wish = Wish::quick_load; }));
    first.rows.push_back(action("Leave the game", "Ends the program. Save the game first.", [] { g_wish = Wish::quit; }));
    g_book = Book{};
    g_book.pages = {first, picture_page(), game_page(true), speed_page(true)};
    g_presses = Presses{};
    g_open = g_changed = true;
}

void close_menu() {
    if (!g_open) return;
    g_open = false;
    g_changed = true;
    save_settings();
}

Wish menu_buttons(unsigned held, std::uint64_t milliseconds) {
    if (!g_open) return Wish::none;
    const unsigned pressed = g_presses.take(held, milliseconds);
    g_wish = pressed & (ui::back | ui::start) ? Wish::resume : Wish::none;
    if (g_book.press(pressed)) g_changed = true;
    return g_wish;
}

void menu_news(const std::string &text, std::uint64_t milliseconds) {
    g_news = text;
    g_news_until = milliseconds + 2500;
    g_changed = true;
}

void menu_speed(double pictures, double shown) {
    char text[48];
    std::snprintf(text, sizeof text, "%.0f %%   %.0f fps", pictures / (60000.0 / 1001.0) * 100.0, shown);
    if (text == g_speed) return;
    g_speed = text;
    g_changed = true;
}

Panel menu_panel(std::uint64_t milliseconds, bool &changed) {
    static int showed = -1;
    if (!g_news.empty() && milliseconds >= g_news_until) g_news.clear();
    const int what = g_open ? 0 : !g_news.empty() ? 1 : setting("show_speed", 0) && !g_speed.empty() ? 2 : 3;
    changed = g_changed || what != showed;
    showed = what;
    g_changed = false;
    switch (what) {
    case 0:
        if (changed) draw_menu();
        return {g_menu.pixels(), kWide, kHigh, (1280 - kWide) / 2, (720 - kHigh) / 2};
    case 1:
        if (changed) {
            g_line.clear(colors::night);
            g_line.fill(0, 0, 4, g_line.height(), colors::accent);
            g_line.text(20, 29, Size::small, colors::ink, g_news);
        }
        return {g_line.pixels(), g_line.width(), g_line.height(), 40, 40};
    case 2:
        if (changed) {
            g_corner.clear(colors::night);
            g_corner.text(14, 24, Size::small, colors::ink, g_speed);
        }
        return {g_corner.pixels(), g_corner.width(), g_corner.height(), 1280 - g_corner.width() - 16, 16};
    default: return {};
    }
}

}  // namespace port
