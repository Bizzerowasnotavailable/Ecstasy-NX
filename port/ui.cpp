#include "ui.hpp"

#include <algorithm>
#include <cmath>
#include <array>
#include <cstring>

#include "settings.hpp"

namespace port::ui {

namespace {

// The letters: Aileron Regular by Sora Sagano (CC0), drawn once in three sizes. The file is "EFNT", the number of sizes, for each size its
// height, ascent and descent and 95 letters (from the space on) of {u32 place, u8 width, u8 height, i8 left, i8 top, u16 advance * 16},
// then the letters' pixels: 4 bits each, the left one in the low half of a byte, every line in whole bytes.
constexpr unsigned char kFont[] = {
#embed "font.dat"
};

constexpr int kSizes = 3, kLetters = 95, kLetterBytes = 10, kSizeBytes = 3 + kLetters * kLetterBytes, kPixels = 5 + kSizes * kSizeBytes;
static_assert(sizeof kFont > kPixels);

struct Letter {
    const unsigned char *pixels;
    int width, height, left, top, advance;
};

const unsigned char *size_part(Size size) { return kFont + 5 + static_cast<int>(size) * kSizeBytes; }

Letter letter(Size size, char c) {
    const auto u = static_cast<unsigned char>(c);
    const int index = u < 32 || u > 126 ? '?' - 32 : u - 32;
    const unsigned char *p = size_part(size) + 3 + index * kLetterBytes;
    const std::uint32_t place = p[0] | p[1] << 8 | p[2] << 16 | static_cast<std::uint32_t>(p[3]) << 24;
    return {kFont + kPixels + place, p[4], p[5], static_cast<signed char>(p[6]), static_cast<signed char>(p[7]), p[8] | p[9] << 8};
}

std::uint32_t packed(Color c) { return c.r | c.g << 8 | c.b << 16 | 0xFF000000u; }

}  // namespace

int text_width(Size size, std::string_view s) {
    int sum = 0;
    for (const char c : s) sum += letter(size, c).advance;
    return (sum + 15) / 16;
}

int line_height(Size size) { return size_part(size)[1] + size_part(size)[2]; }

void Canvas::clear(Color c) { std::fill(pixels_.begin(), pixels_.end(), packed(c)); }

void Canvas::slope(Color top, Color bottom) {
    for (int y = 0; y < height_; ++y) {
        const auto between = [&](int a, int b) { return static_cast<std::uint8_t>(a + (b - a) * y / std::max(height_ - 1, 1)); };
        std::fill_n(pixels_.begin() + static_cast<std::ptrdiff_t>(y) * width_, width_, packed({between(top.r, bottom.r), between(top.g, bottom.g), between(top.b, bottom.b)}));
    }
}

void Canvas::blend(int x, int y, Color c, int share) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    std::uint32_t &to = pixels_[static_cast<std::size_t>(y) * width_ + x];
    const int a = c.a * share / 255;
    const auto mix = [a](std::uint32_t old, int now) { return static_cast<std::uint32_t>((static_cast<int>(old & 0xFF) * (255 - a) + now * a + 127) / 255); };
    to = mix(to, c.r) | mix(to >> 8, c.g) << 8 | mix(to >> 16, c.b) << 16 | (to & 0xFF000000u);
}

void Canvas::run(int x, int y, int n, Color c) {
    if (y < 0 || y >= height_) return;
    const int first = std::max(x, 0), last = std::min(x + n, width_);
    if (first >= last) return;
    std::uint32_t *const row = &pixels_[static_cast<std::size_t>(y) * width_];
    if (c.a == 255) {
        std::fill(row + first, row + last, packed(c));
        return;
    }
    // blend() for a whole line; the fourth byte (always 255) stays as it is
    const std::uint32_t rest = 255u - c.a, add[4] = {c.r * std::uint32_t{c.a} + 127, c.g * std::uint32_t{c.a} + 127, c.b * std::uint32_t{c.a} + 127, 255u * c.a + 127};
    auto *const bytes = reinterpret_cast<std::uint8_t *>(row + first);
    for (int i = 0; i < (last - first) * 4; i += 4)
        for (int k = 0; k < 4; ++k) bytes[i + k] = static_cast<std::uint8_t>((bytes[i + k] * rest + add[k]) / 255);
}

void Canvas::box(int x, int y, int w, int h, int radius, Color c) {
    for (int j = 0; j < h; ++j) {
        const int dy = std::max({radius - j - 1, j - (h - radius), 0}), corner = dy ? std::min(radius - 1, w / 2) : 0;
        for (int i = 0; i < corner; ++i) {
            // how far this pixel's middle lies outside the corner's circle, in 1/16 pixels: the edge is smoothed over one pixel
            const int dx = radius - i - 1, far = static_cast<int>(std::sqrt(static_cast<double>(dx * dx + dy * dy) * 256.0));
            const int share = std::clamp((radius * 16 - far) * 16 + 128, 0, 255);
            if (!share) continue;
            blend(x + i, y + j, c, share);
            blend(x + w - 1 - i, y + j, c, share);
        }
        run(x + corner, y + j, w - 2 * corner, c);
    }
}

int Canvas::text(int x, int y, Size size, Color c, std::string_view s) {
    int at = x * 16;
    for (const char ch : s) {
        const Letter l = letter(size, ch);
        const int left = (at + 8) / 16 + l.left, line = (l.width + 1) / 2;
        for (int j = 0; j < l.height; ++j)
            for (int i = 0; i < l.width; ++i) {
                const int share = l.pixels[j * line + i / 2] >> (i & 1 ? 4 : 0) & 15;
                if (share) blend(left + i, y + l.top + j, c, share * 17);
            }
        at += l.advance;
    }
    return (at + 15) / 16;
}

int Canvas::lines(int x, int y, int width, Size size, Color c, std::string_view s) {
    std::string line;
    const auto put = [&] {
        text(x, y, size, c, line);
        y += line_height(size);
        line.clear();
    };
    while (!s.empty()) {
        const std::size_t end = std::min(s.find_first_of(" \n"), s.size());
        const std::string word(s.substr(0, end));
        if (!line.empty() && text_width(size, line + " " + word) > width) put();
        if (!line.empty()) line += ' ';
        line += word;
        if (end < s.size() && s[end] == '\n') put();
        s.remove_prefix(std::min(end + 1, s.size()));
    }
    if (!line.empty()) put();
    return y;
}

unsigned Presses::take(unsigned held, std::uint64_t now) {
    if (blocked_) {
        if (held) return 0;
        blocked_ = false;
    }
    const unsigned fresh = held & ~held_, turning = held & (up | down | left | right);
    unsigned pressed = fresh;
    if (fresh) again_ = now + 400;
    else if (turning && now >= again_) {
        pressed = turning;
        again_ = now + 90;
    }
    held_ = held;
    return pressed;
}

Row toggle(std::string label, std::string setting, int usual, std::string help, std::function<void()> changed) {
    return choice(std::move(label), std::move(setting), usual, 0, {"Off", "On"}, std::move(help), std::move(changed));
}

Row choice(std::string label, std::string setting, int usual, int least, std::vector<std::string> names, std::string help, std::function<void()> changed) {
    Row r;
    r.label = std::move(label);
    r.setting = std::move(setting);
    r.usual = usual;
    r.least = least;
    r.most = least + static_cast<int>(names.size()) - 1;
    r.names = std::move(names);
    r.help = std::move(help);
    r.act = std::move(changed);
    return r;
}

Row number(std::string label, std::string setting, int usual, int least, int most, int step, std::string unit, std::string help, std::function<void()> changed) {
    Row r;
    r.label = std::move(label);
    r.setting = std::move(setting);
    r.usual = usual;
    r.least = least;
    r.most = most;
    r.step = step;
    r.unit = std::move(unit);
    r.help = std::move(help);
    r.act = std::move(changed);
    return r;
}

Row percent(std::string label, std::string setting, int usual, int least, int most, int step, int whole, std::string help, std::function<void()> changed) {
    Row r = number(std::move(label), std::move(setting), usual, least, most, step, " %", std::move(help), std::move(changed));
    r.whole = whole;
    return r;
}

Row action(std::string label, std::string help, std::function<void()> act) {
    Row r;
    r.label = std::move(label);
    r.help = std::move(help);
    r.act = std::move(act);
    return r;
}

Row note(std::string text) {
    Row r;
    r.label = std::move(text);
    return r;
}

bool Book::step_row(int by) {
    const std::vector<Row> &rows = pages[page].rows;
    const int n = static_cast<int>(rows.size());
    for (int i = 1; i <= n; ++i) {
        const int to = ((row + by * i) % n + n) % n;
        if (can_choose(rows[to])) {
            const bool moved = to != row;
            row = to;
            return moved;
        }
    }
    return false;
}

bool Book::step_page(int by) {
    const int n = static_cast<int>(pages.size());
    if (n < 2) return false;
    page = (page + by + n) % n;
    first_ = 0;
    row = -1;
    step_row(1);
    row = std::max(row, 0);
    return true;
}

bool Book::change(int by, bool around) {
    const Row &r = pages[page].rows[row];
    if (r.setting.empty()) return false;
    const int old = std::clamp(setting(r.setting, r.usual), r.least, r.most);
    int now = old + by * r.step;
    if (around && now > r.most) now = r.least;
    now = std::clamp(now, r.least, r.most);
    if (now == old) return false;
    set_setting(r.setting, now);
    if (r.act) r.act();
    return true;
}

bool Book::press(unsigned buttons) {
    if (pages.empty()) return false;
    bool changed = false;
    if (buttons & previous) changed |= step_page(-1);
    if (buttons & next) changed |= step_page(1);
    if (pages[page].rows.empty()) return changed;
    if (!can_choose(pages[page].rows[row])) changed |= step_row(1);
    if (buttons & up) changed |= step_row(-1);
    if (buttons & down) changed |= step_row(1);
    if (buttons & left) changed |= change(-1, false);
    if (buttons & right) changed |= change(1, false);
    if (buttons & accept) {
        const Row &r = pages[page].rows[row];
        if (!r.setting.empty()) changed |= change(1, true);
        else if (r.act) {
            const std::function<void()> act = r.act;  // it may change the pages
            act();
            changed = true;
        }
    }
    return changed;
}

void Book::draw(Canvas &canvas, int x, int y, int w, int h) const {
    if (pages.empty()) return;
    // the pages' names
    int at = x;
    if (pages.size() > 1) {
        for (int i = 0; i < static_cast<int>(pages.size()); ++i) {
            const int tw = text_width(Size::normal, pages[i].title);
            const bool here = i == page;
            canvas.text(at, y + 28, Size::normal, here ? colors::ink : colors::faint, pages[i].title);
            if (here) canvas.box(at, y + 40, tw, 4, 2, colors::accent);
            at += tw + 36;
        }
        canvas.fill(x, y + 50, w, 1, colors::line);
        y += 62;
        h -= 62;
    }
    const std::vector<Row> &rows = pages[page].rows;
    constexpr int kRow = 46, kHelp = 78;
    const int fit = std::max((h - kHelp) / kRow, 1), n = static_cast<int>(rows.size());
    first_ = std::clamp(first_, std::max(row - fit + 1, 0), std::max(row, 0));
    first_ = std::clamp(first_, 0, std::max(n - fit, 0));
    for (int i = first_; i < std::min(n, first_ + fit); ++i) {
        const Row &r = rows[i];
        const int top = y + (i - first_) * kRow, base = top + 31;
        const bool here = i == row && can_choose(r);
        if (here) {
            canvas.box(x, top, w, kRow - 4, 8, colors::marked);
            canvas.box(x, top + 8, 4, kRow - 20, 2, colors::accent);
        }
        if (!can_choose(r)) {
            canvas.lines(x + 14, base - 2, w - 28, Size::small, colors::faint, r.label);
            continue;
        }
        canvas.text(x + 18, base, Size::normal, colors::ink, r.label);
        std::string value;
        int share = -1;
        const int now = r.setting.empty() ? 0 : std::clamp(setting(r.setting, r.usual), r.least, r.most);
        if (!r.names.empty()) value = r.names[now - r.least];
        else if (r.setting.empty()) value = r.unit;
        else {
            value = std::to_string(r.whole ? (now * 100 + r.whole / 2) / r.whole : now) + r.unit;
            share = (now - r.least) * 200 / std::max(r.most - r.least, 1);
        }
        const int right = x + w - 18, tw = text_width(Size::normal, value);
        const bool off = !r.names.empty() && r.names.size() == 2 && r.names[0] == "Off" && now == r.least;
        canvas.text(right - tw, base, Size::normal, off ? colors::faint : here ? colors::accent : colors::sea, value);
        if (share >= 0) {
            const int left = right - 300;
            canvas.box(left, top + 19, 200, 6, 3, colors::line);
            canvas.box(left, top + 19, std::max(share, 6), 6, 3, here ? colors::accent : colors::sea);
        }
    }
    // a page that goes on below or above
    if (first_ > 0) canvas.text(x + w / 2 - 6, y - 2, Size::small, colors::faint, "^");
    if (first_ + fit < n) canvas.text(x + w / 2 - 6, y + fit * kRow + 12, Size::small, colors::faint, "v");
    if (row < n && can_choose(rows[row]) && !rows[row].help.empty()) canvas.lines(x + 14, y + h - 40, w - 28, Size::small, colors::faint, rows[row].help);
}

void draw_hints(Canvas &canvas, int x, int y, const std::vector<Hint> &hints) {
    for (const Hint &h : hints) {
        const int tw = text_width(Size::small, h.button), wide = std::max(tw + 14, 28);
        canvas.box(x, y - 21, wide, 28, 14, colors::marked);
        canvas.text(x + (wide - tw) / 2, y, Size::small, colors::ink, h.button);
        x = canvas.text(x + wide + 8, y, Size::small, colors::faint, h.text) + 26;
    }
}

}  // namespace port::ui
