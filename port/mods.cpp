#include "mods.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <map>
#include <stdexcept>
#include <sys/stat.h>

#include <ps2/disc.hpp>
#include <ps2/memory.hpp>
#include <ps2/os.hpp>

#include "settings.hpp"

namespace port {
namespace {

namespace disc = ps2::disc;

constexpr char kTexts[] = "TEXT/AMERICAN.GXT", kModels[] = "MODELS/GTA3.IMG";
constexpr std::size_t kRecord = 32;             // of an archive's list: first sector, sectors, name (24)
constexpr char kNoFile[24] = "-.-";
constexpr std::size_t kLargest = 64u << 20;     // no single file of this game that makes sense to change is larger

std::vector<Mod> g_mods;

// An archive: the .IMG holds the files, the .DIR beside it says where in it they lie.
struct Archive {
    std::uint32_t sector = 0;
    std::vector<std::uint8_t> list;
    bool changed = false;
};
std::map<std::string, Archive> g_archives;
std::map<std::string, std::u16string> g_texts;  // empty until a mod changes one
bool g_texts_changed = false;

std::uint32_t u32(const std::uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | std::uint32_t{p[3]} << 24; }
void put32(std::uint8_t *p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
std::vector<std::uint8_t> bytes(std::string_view s) { return {s.begin(), s.end()}; }

std::string disc_path(std::string s) {
    for (char &c : s) c = c == '\\' ? '/' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

bool is_folder(const std::string &path) {
    struct stat what{};
    return stat(path.c_str(), &what) == 0 && S_ISDIR(what.st_mode);
}

bool is_file(const std::string &path) {
    struct stat what{};
    return stat(path.c_str(), &what) == 0 && S_ISREG(what.st_mode);
}

std::vector<std::string> names_in(const std::string &folder) {
    std::vector<std::string> found;
    if (DIR *d = opendir(folder.c_str())) {
        while (const dirent *e = readdir(d))
            if (e->d_name[0] != '.') found.emplace_back(e->d_name);
        closedir(d);
    }
    std::sort(found.begin(), found.end());
    return found;
}

std::vector<std::uint8_t> read_sectors(std::uint32_t sector, std::uint64_t size, const std::string &path) {
    if (size > kLargest) throw std::runtime_error(path + " is too large to be read whole");
    std::vector<std::uint8_t> data((size + disc::kSector - 1) / disc::kSector * disc::kSector);
    if (!data.empty() && !disc::read(sector, static_cast<std::uint32_t>(data.size() / disc::kSector), data.data())) throw std::runtime_error(path + " cannot be read");
    data.resize(size);
    return data;
}

disc::Entry entry_of(const std::string &path) {
    const auto entry = disc::find(path);
    if (!entry || entry->directory) throw std::runtime_error("the disc has no file " + path);
    return *entry;
}

// "MODELS/GTA3.IMG/INFERNUS.DFF" into the archive and the name in it; an empty name: a file of the disc itself
std::string split(std::string &path) {
    const std::size_t at = path.find(".IMG/");
    if (at == std::string::npos) return {};
    const std::string name = path.substr(at + 5);
    path.resize(at + 4);
    if (name.empty() || name.size() > 23) throw std::runtime_error("\"" + name + "\" cannot be a name in an archive");
    return name;
}

Archive &archive(const std::string &path) {
    const auto known = g_archives.find(path);
    if (known != g_archives.end()) return known->second;
    const std::string list = path.substr(0, path.size() - 3) + "DIR";
    const disc::Entry entry = entry_of(list);
    Archive a;
    a.sector = entry_of(path).sector;
    a.list = read_sectors(entry.sector, entry.size, list);
    return g_archives[path] = std::move(a);
}

// The game keeps a file's place in an archive in 20 bits (and its size in 12), so a changed one cannot lie behind the disc's end. But the disc
// has six copies of the largest archive, for the drive's sake. The game leaves out one that is at kNowhere, and then its sectors are free. (To
// put them all where the first one is does not work: the game checks that they are as large as it and somewhere else, and stops otherwise.)
constexpr int kCopies = 6;
constexpr std::uint32_t kNowhere = 0xFFFFFFFFu;
std::string copy_name(int n) { return "MODELS/GTA3_" + std::to_string(n) + ".IMG"; }
std::vector<disc::Entry> g_copies;
std::size_t g_copy = 0;         // the one that is being filled ...
std::uint32_t g_copy_used = 0;  // ... and how many of its sectors are taken

std::uint32_t room_in_copies(std::uint32_t sectors) {
    if (g_copies.empty()) {
        for (int n = 1; n <= kCopies; ++n) {
            g_copies.push_back(entry_of(copy_name(n)));
            disc::place(copy_name(n), {kNowhere, g_copies.back().size, false});
        }
        g_copy = g_copy_used = 0;
    }
    for (; g_copy < g_copies.size(); ++g_copy, g_copy_used = 0) {
        if (g_copy_used + sectors > g_copies[g_copy].size / disc::kSector) continue;
        g_copy_used += sectors;
        return g_copies[g_copy].sector + g_copy_used - sectors;
    }
    return 0;
}

std::uint8_t *record(Archive &a, const std::string &name) {
    for (std::size_t at = 0; at + kRecord <= a.list.size(); at += kRecord) {
        const char *const n = reinterpret_cast<const char *>(&a.list[at + 8]);
        if (disc_path(std::string(n, strnlen(n, 24))) == name) return &a.list[at];
    }
    return nullptr;
}

void read_texts() {
    if (!g_texts.empty()) return;
    const std::string d = read_game_file(kTexts);
    const auto *const p = reinterpret_cast<const std::uint8_t *>(d.data());
    // TABL, one table (the name MAIN and where it is); there TKEY with the names and TDAT with the letters, two bytes each
    const std::size_t table = d.size() > 20 ? u32(p + 16) : d.size();
    const std::size_t names = table + 8 <= d.size() ? u32(p + table + 4) : 0, letters = table + 16 + names;
    if (d.compare(0, 4, "TABL") != 0 || u32(p + 4) != 12 || letters > d.size() || d.compare(table, 4, "TKEY") != 0 || d.compare(letters - 8, 4, "TDAT") != 0)
        throw std::runtime_error(std::string(kTexts) + " is not laid out as expected");
    for (std::size_t at = table + 8; at + 12 <= letters - 8; at += 12) {
        std::u16string text;
        for (std::size_t i = letters + u32(p + at); i + 2 <= d.size() && (p[i] || p[i + 1]); i += 2) text += static_cast<char16_t>(p[i] | p[i + 1] << 8);
        g_texts[std::string(d.data() + at + 4, strnlen(d.data() + at + 4, 8))] = std::move(text);
    }
}

void write_texts() {
    if (!g_texts_changed) return;
    std::u16string data;
    std::vector<std::uint8_t> names;
    for (const auto &[name, text] : g_texts) {
        std::uint8_t entry[12] = {};
        put32(entry, static_cast<std::uint32_t>(data.size() * 2));
        std::memcpy(entry + 4, name.data(), std::min<std::size_t>(name.size(), 7));
        names.insert(names.end(), entry, entry + 12);
        data += text;
        data += u'\0';
    }
    std::vector<std::uint8_t> out(20 + 8);
    std::memcpy(out.data(), "TABL", 4);
    put32(&out[4], 12);
    std::memcpy(&out[8], "MAIN", 4);
    put32(&out[16], 20);
    std::memcpy(&out[20], "TKEY", 4);
    put32(&out[24], static_cast<std::uint32_t>(names.size()));
    out.insert(out.end(), names.begin(), names.end());
    const std::size_t at = out.size();
    out.resize(at + 8 + data.size() * 2);
    std::memcpy(&out[at], "TDAT", 4);
    put32(&out[at + 4], static_cast<std::uint32_t>(data.size() * 2));
    std::memcpy(&out[at + 8], data.data(), data.size() * 2);
    const auto size = static_cast<std::uint32_t>(out.size());
    disc::place(kTexts, {disc::put(std::move(out)), size, false});
}

void read_mod_ini(Mod &mod) {
    std::FILE *f = ps2::os::open(mod.path + "/mod.ini", "rb");
    if (!f) return;
    char line[512];
    while (std::fgets(line, sizeof line, f)) {
        const std::string text = line;
        const std::size_t eq = text.find('=');
        if (text[0] == '#' || eq == std::string::npos) continue;
        const std::string name = trimmed(text.substr(0, eq)), value = trimmed(text.substr(eq + 1));
        if (value.empty()) continue;
        if (name == "name") mod.name = value;
        else if (name == "version") mod.version = value;
        else if (name == "author") mod.author = value;
        else if (name == "about") mod.about = value;
    }
    std::fclose(f);
}

// What the mods change is put into the opened disc.
void put_files() {
    g_archives.clear();
    g_copies.clear();
    g_texts.clear();
    g_texts_changed = false;
    std::size_t files = 0;
    const auto take = [&](const auto &self, const std::string &folder, const std::string &path) -> void {
        for (const std::string &n : names_in(folder)) {
            if (is_folder(folder + "/" + n)) {
                self(self, folder + "/" + n, path + n + "/");
            } else {
                write_game_file(path + n, read_whole_file(folder + "/" + n));
                ++files;
            }
        }
    };
    for (const Mod &m : g_mods) {
        try {
            files = 0;
            take(take, m.path + "/files", "");
            std::fprintf(stderr, "[mods] %s %s: %zu files\n", m.id.c_str(), m.version.c_str(), files);
        } catch (const std::exception &e) {
            mod_trouble(m, e.what());
        }
        if (is_file(m.path + "/data.lua")) run_data_script(m);
    }
    write_texts();
    for (auto &[path, a] : g_archives) {
        if (!a.changed) continue;
        const auto size = static_cast<std::uint32_t>(a.list.size());
        disc::place(path.substr(0, path.size() - 3) + "DIR", {disc::put(std::move(a.list)), size, false});
    }
    g_archives.clear();
}

}  // namespace

std::vector<Mod> installed_mods() {
    std::vector<Mod> mods;
    for (const std::string &n : names_in("mods"))
        if (is_folder("mods/" + n)) mods.push_back({n, "mods/" + n, n, "", "", ""});
    for (Mod &m : mods) read_mod_ini(m);
    return mods;
}

std::vector<Mod> chosen_mods() {
    std::vector<Mod> mods;
    std::string named = ps2::os::env("PS2_MODS");
    if (named.empty()) {
        for (Mod &m : installed_mods())
            if (setting("mod." + m.id, 0)) mods.push_back(std::move(m));
        return mods;
    }
    std::replace(named.begin(), named.end(), '\\', '/');
    for (std::size_t at = 0; at < named.size();) {
        const std::size_t end = std::min(named.find(';', at), named.size());
        std::string path = named.substr(at, end - at);
        while (!path.empty() && path.back() == '/') path.pop_back();
        const std::string id = path.substr(path.rfind('/') + 1);
        if (!path.empty()) mods.push_back({id, path, id, "", "", ""}), read_mod_ini(mods.back());
        at = end + 1;
    }
    return mods;
}

bool load_mods() {
    g_mods = chosen_mods();
    if (g_mods.empty()) return false;
    disc::opened = put_files;
    if (disc::is_open()) put_files();
    start_scripts(g_mods);
    return true;
}

std::u16string game_letters(std::string_view s) {
    std::u16string out;
    for (const char c : s)
        if ((static_cast<unsigned char>(c) & 0xC0u) != 0x80u) out += static_cast<unsigned char>(c) < 0x80u ? static_cast<char16_t>(c) : u'?';
    return out;
}

std::string read_whole_file(const std::string &path) {
    std::FILE *f = ps2::os::open(path, "rb");
    if (!f) throw std::runtime_error("cannot open " + path);
    std::string data;
    char block[16384];
    for (std::size_t n; (n = std::fread(block, 1, sizeof block, f)) > 0;) data.append(block, n);
    std::fclose(f);
    return data;
}

std::string read_game_file(const std::string &name) {
    if (!disc::is_open()) throw std::runtime_error("the game's files can only be read before the game starts (data.lua)");
    std::string path = disc_path(name);
    const std::string inner = split(path);
    std::vector<std::uint8_t> data;
    if (inner.empty()) {
        const disc::Entry entry = entry_of(path);
        data = read_sectors(entry.sector, entry.size, path);
    } else {
        Archive &a = archive(path);
        const std::uint8_t *const r = record(a, inner);
        if (!r) throw std::runtime_error(path + " has no file " + inner);
        data = read_sectors(a.sector + u32(r), std::uint64_t{u32(r + 4)} * disc::kSector, name);
    }
    return {data.begin(), data.end()};
}

void write_game_file(const std::string &name, std::string_view data) {
    std::string path = disc_path(name);
    const std::string inner = split(path);
    if (inner.empty()) {
        if (path == kTexts) g_texts.clear();
        if (!disc::find(path)) std::fprintf(stderr, "[mods] %s is new: the game has no such file\n", path.c_str());
        disc::place(path, {disc::put(bytes(data)), static_cast<std::uint32_t>(data.size()), false});
        return;
    }
    Archive &a = archive(path);
    const auto sectors = static_cast<std::uint32_t>((data.size() + disc::kSector - 1) / disc::kSector);
    const std::uint32_t at = room_in_copies(sectors);
    if (sectors > 0xFFF || at < a.sector || at - a.sector > 0xFFFFF) throw std::runtime_error("no room for " + name + ": it or all changed files of the archives together are too large");
    std::uint8_t *r = record(a, inner);
    if (path == kModels || !r) {
        // The game takes models that follow each other in this list for neighbours on the disc and reads them in one go. A name of no known kind
        // ends such a row: one stays where the file was, one goes in front of its new place at the end.
        if (r) std::memcpy(r + 8, kNoFile, sizeof kNoFile);
        const std::size_t end = a.list.size();
        a.list.resize(end + 2 * kRecord);
        std::memcpy(&a.list[end + 8], kNoFile, sizeof kNoFile);
        r = &a.list[end + kRecord];
        std::memcpy(r + 8, inner.data(), inner.size());
    }
    put32(r, disc::put(bytes(data), at) - a.sector);
    put32(r + 4, sectors);
    a.changed = true;
}

void set_game_text(const std::string &key, const std::string &text) {
    if (key.empty() || key.size() > 7) throw std::runtime_error("\"" + key + "\" cannot be the name of a text: 1 to 7 letters");
    read_texts();
    g_texts[key] = game_letters(text);
    g_texts_changed = true;
}

}  // namespace port
