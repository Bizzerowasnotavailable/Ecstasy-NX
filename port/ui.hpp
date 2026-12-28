// The port's own screens: a small canvas, and pages of settings that are chosen with the controller. The launcher (launcher.cpp) and the
// menu over the running game (menu.cpp) are both made of these. Nothing here knows about the console, so all of it runs on a PC too.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace port::ui {

struct Color {
    std::uint8_t r, g, b, a = 255;
};

enum class Size { small, normal, large };

// Pixels with red in the lowest byte, as the console's screen and the renderer's overlay take them.
class Canvas {
public:
    Canvas(int width, int height) : width_(width), height_(height), pixels_(static_cast<std::size_t>(width) * height) {}
    int width() const { return width_; }
    int height() const { return height_; }
    const std::uint32_t *pixels() const { return pixels_.data(); }

    void clear(Color c);
    void slope(Color top, Color bottom);  // the whole canvas, from one colour to the other
    void fill(int x, int y, int w, int h, Color c) { box(x, y, w, h, 0, c); }
    void box(int x, int y, int w, int h, int radius, Color c);
    // x is the left end of the line and y its base; the place after the last letter is returned.
    int text(int x, int y, Size size, Color c, std::string_view s);
    // The same in lines of at most `width`; the base of the line after the last one is returned.
    int lines(int x, int y, int width, Size size, Color c, std::string_view s);

private:
    void blend(int x, int y, Color c, int share);  // share: 0 to 255
    void run(int x, int y, int n, Color c);        // n pixels to the right
    int width_, height_;
    std::vector<std::uint32_t> pixels_;
};

int text_width(Size size, std::string_view s);
int line_height(Size size);

// What the controller's buttons mean on these screens.
enum Button : unsigned { up = 1, down = 2, left = 4, right = 8, accept = 16, back = 32, previous = 64, next = 128, start = 256 };

// Held buttons into presses: a direction that stays held repeats, the others count once.
class Presses {
public:
    unsigned take(unsigned held, std::uint64_t milliseconds);

private:
    unsigned held_ = 0;
    std::uint64_t again_ = 0;
    bool blocked_ = true;  // nothing counts until every button was let go
};

// One line of a page: a switch, a choice, a number, or something to do.
struct Row {
    std::string label, help;
    std::string setting;             // its name in settings.ini; empty: a line with something to do, or only to read
    int usual = 0;                   // the value while the file has none
    int least = 0, most = 1, step = 1;
    std::vector<std::string> names;  // what the values from `least` on are called; none: the number itself
    std::string unit;                // behind the number; of a line with something to do: what it says on the right
    int whole = 0;                   // this value is shown as 100 %, the others in proportion
    std::function<void()> act;       // for the accept button; with a setting: after each change
};

struct Page {
    std::string title;
    std::vector<Row> rows;
};

Row toggle(std::string label, std::string setting, int usual, std::string help, std::function<void()> changed = {});
Row choice(std::string label, std::string setting, int usual, int least, std::vector<std::string> names, std::string help, std::function<void()> changed = {});
Row number(std::string label, std::string setting, int usual, int least, int most, int step, std::string unit, std::string help, std::function<void()> changed = {});
// A number that is shown as a share of `whole`.
Row percent(std::string label, std::string setting, int usual, int least, int most, int step, int whole, std::string help, std::function<void()> changed = {});
Row action(std::string label, std::string help, std::function<void()> act);
Row note(std::string text);

// Pages beside each other and the place in them.
class Book {
public:
    std::vector<Page> pages;

    // True when something on the screen changed.
    bool press(unsigned buttons);
    void draw(Canvas &canvas, int x, int y, int w, int h) const;
    int page = 0, row = 0;

private:
    bool step_row(int by);
    bool step_page(int by);
    bool change(int by, bool around);
    static bool can_choose(const Row &r) { return r.act || !r.setting.empty(); }
    mutable int first_ = 0;  // the first row that is drawn, when a page is longer than the screen
};

// The hints at the bottom of a screen: a button's letter in a disc and what it does.
struct Hint {
    const char *button, *text;
};
void draw_hints(Canvas &canvas, int x, int y, const std::vector<Hint> &hints);

namespace colors {
inline constexpr Color night{24, 14, 46}, dusk{120, 38, 104}, panel{20, 12, 38, 235}, ink{246, 240, 252}, faint{178, 164, 200}, accent{255, 110, 170}, sea{72, 214, 206},
    marked{255, 255, 255, 28}, line{255, 255, 255, 40};
}  // namespace colors

}  // namespace port::ui
