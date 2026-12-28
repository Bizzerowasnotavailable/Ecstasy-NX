// Lua for the mods. main.lua runs with the game: every command of the game's own script language is a function there (game.create_car(...)).
// The game's script engine runs them itself: a script thread of our own is put into its list each time it runs its scripts, and whenever that
// thread is about to take its next command, Lua goes on until it wants one and puts it there.
#include "mods.hpp"

#include <algorithm>
#include <cctype>
#include <climits>  // before Lua: devkitA64's limits.h leaves out LLONG_MAX in C++
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

#include <ps2/disc.hpp>
#include <ps2/memory.hpp>
#include <ps2/system.hpp>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

namespace port {
namespace {

// Places in the game's script engine (config/probes.txt), CTheScripts::Process and CRunningScript::Process in the names the modding community uses
constexpr std::uint32_t kTurn = 0x0020E7C4u;     // all script threads are about to run; the first one of the list was not read yet
constexpr std::uint32_t kCommand = 0x0020E0F8u;  // the thread in s0 is about to take its next command
constexpr std::uint32_t kLookup = 0x001953ACu;   // CText::Get has found a text: its name is in s1, its words are in v0
constexpr std::uint32_t kScripts = 0x0054B580u;  // the room for the scripts: instruction pointers count from here
constexpr std::uint32_t kFirst = 0x004B0568u;    // the first thread of the list
constexpr std::uint32_t kTime = 0x004B0DCCu;     // the game's clock in milliseconds; it stands still while the game is paused
constexpr std::uint32_t kPlayer = 0x005C6EC0u;   // the player's figure, 0 before there is one
constexpr std::uint32_t kPad = 0x005C0380u;      // the first controller: 20 values as they are, then 20 as they were a picture ago
// Our thread and its commands lie at the end of the room for the main script (205,000 bytes; the game's own needs 172,972), and before them the
// words of the mods, 256 letters with two bytes each: as many as fit behind the script.
constexpr std::uint32_t kOurs = kScripts + 0x31000u, kCode = kOurs + 0x100u;
constexpr std::uint32_t kWords = 512, kMostWords = 64;
constexpr std::uint32_t kThreadSize = 0x88;
enum Field : std::uint32_t { fNext = 0, fPrevious = 4, fName = 8, fPointer = 0x10, fValues = 0x30, fActive = 0x78, fAnswer = 0x79 };

struct Command {
    std::uint16_t code;
    const char *name, *takes, *gives;  // i a whole number, f a number with a point, t the name of a text
    bool asks;                         // the answer is yes or no
};
constexpr Command kCommands[] = {
#define C(code, name, takes, gives, asks) {code, #name, takes, gives, asks != 0},
#include "commands.inc"
#undef C
};

constexpr const char *kButtons[] = {"leftx", "lefty", "rightx", "righty", "l1", "l2", "r1", "r2", "up", "down", "left", "right", "start", "select", "square", "triangle", "cross", "circle", "l3", "r3"};

// What is easier said in Lua
constexpr char kPrelude[] = R"lua(
PLAYER = 0
function say(words, ms) game.print_now(text(words), ms or 3000, 1) end
function help(words) game.print_help(text(words)) end
function big(words, ms, style) game.print_big(text(words), ms or 3000, style or 1) end
function draw_text(x, y, words, look)
  look = look or {}
  game.use_text_commands(1)
  game.set_text_scale(look.width or (look.size or 1) * 0.5, look.height or (look.size or 1) * 2)
  game.set_text_colour(look.r or 255, look.g or 255, look.b or 255, look.a or 255)
  game.set_text_centre(look.centre and 1 or 0)
  game.set_text_right_justify(look.right and 1 or 0)
  game.set_text_proportional(1)
  game.set_text_wrapx(640)  -- it stays set, and a car's name wider than it keeps the game counting lines for ever
  game.display_text(x, y, text(words, true))
end
function load_model(id)
  game.request_model(id)
  while not game.has_model_loaded(id) do wait(0) end
end
function set_value(path, row, column, value)
  local first, found = {}, false
  for word in tostring(row):upper():gmatch("%S+") do first[#first + 1] = word end
  local all = read_file(path):gsub("[^\r\n]+", function(line)
    if found or line:match("^%s*[;#]") then return end
    local n, from, to = 0
    for a, word, b in line:gmatch("()([^%s,]+)()") do
      n = n + 1
      if n <= #first and word:upper() ~= first[n] then return end
      if n == column then from, to = a, b end
    end
    if n < #first or not from then return end
    found = true
    return line:sub(1, from - 1) .. tostring(value) .. line:sub(to)
  end)
  if not found then error(path .. " has no value " .. column .. " in a row " .. row, 2) end
  write_file(path, all)
end
)lua";

struct Script {
    lua_State *lua;
    int kept;  // its place in Lua's registry, which keeps it alive
    const Mod *mod;  // none: it tells of a trouble
    std::uint32_t wakes;
};

std::vector<Mod> g_mods;
std::vector<std::string> g_troubles;  // to be shown once the game can
lua_State *g_lua = nullptr;           // the one of the running game
const Mod *g_loading = nullptr;       // the mod whose data.lua runs
std::vector<Script> g_scripts;
std::size_t g_at = 0;                 // whose turn it is
const Command *g_command = nullptr;   // what it wants from the game
bool g_asked = false;                 // the game has run g_command
std::vector<std::uint8_t> g_code;
int g_starts_in = -1;                 // turns of the script engine with a player until the scripts start; -1: they run or there are none
constexpr int kSettle = 30;           // so many after a game was started or loaded: by then its own scripts have set it up
std::uint32_t g_turns = 0;
// The game shows words by a name that it looks up. So words of a mod get the name MODTXnn, and the look-up is told where they are.
// The first half of the places is for messages, the second for words that are drawn anew for every picture.
std::u16string g_words[kMostWords];
std::uint32_t g_places = 0, g_next[2] = {};

std::uint32_t load(std::uint32_t address) {
    std::uint32_t v;
    std::memcpy(&v, ps2::g_ram + address, 4);
    return v;
}
void store(std::uint32_t address, std::uint32_t v) { std::memcpy(ps2::g_ram + address, &v, 4); }

const Mod &mod_of(lua_State *l) {
    if (g_loading) return *g_loading;
    for (const Script &s : g_scripts)
        if (s.lua == l) return *s.mod;
    return *g_scripts.at(g_at).mod;
}

std::uint32_t words_address(std::uint32_t n) { return kOurs - (g_places - n) * kWords; }

std::string words_name(std::string_view words, bool passing) {
    const std::uint32_t half = g_places / 2, from = passing ? half : 0;
    if (!half) throw std::runtime_error("a mod's MAIN.SCM leaves no room for words");
    std::u16string text = game_letters(words);
    if (text.find(u'~') != std::u16string::npos && text[0] != u'~') text = u"~w~" + text;  // the game draws what comes before the first colour in black
    text.resize(std::min<std::size_t>(text.size(), kWords / 2 - 1));
    std::uint32_t n = from;
    while (n < from + half && g_words[n] != text) ++n;
    if (n == from + half) {  // new, or its place was taken since
        n = from + g_next[passing]++ % half;
        g_words[n] = text;
    }
    text += u'\0';
    std::memcpy(ps2::g_ram + words_address(n), text.data(), text.size() * 2);
    char name[8];
    std::snprintf(name, sizeof name, "MODTX%02u", n % 100);
    return name;
}

// Only a script itself can wait for the game, not a coroutine that it runs: its yield would go to the script.
void must_be_script(lua_State *l) {
    if (g_loading) luaL_error(l, "the game does not run yet: this belongs into main.lua");
    if (g_scripts[g_at].lua != l) luaL_error(l, "this does not work in a coroutine; use thread()");
}

int run_command(lua_State *l) {
    must_be_script(l);
    const Command &c = kCommands[lua_tointeger(l, lua_upvalueindex(1))];
    const int wants = static_cast<int>(std::strlen(c.takes));
    if (lua_gettop(l) != wants) return luaL_error(l, "%s takes %d values, not %d", c.name, wants, lua_gettop(l));
    g_code.assign({static_cast<std::uint8_t>(c.code), static_cast<std::uint8_t>(c.code >> 8)});
    const auto put = [](std::uint8_t kind, const void *p, std::size_t n) {
        if (kind) g_code.push_back(kind);
        g_code.insert(g_code.end(), static_cast<const std::uint8_t *>(p), static_cast<const std::uint8_t *>(p) + n);
    };
    for (int i = 1; i <= wants; ++i) {
        const char kind = c.takes[i - 1];
        if (kind == 'f') {
            const auto v = static_cast<float>(luaL_checknumber(l, i));
            put(6, &v, 4);
        } else if (kind == 'i') {
            const auto v = static_cast<std::int32_t>(lua_isboolean(l, i) ? lua_toboolean(l, i) : luaL_checkinteger(l, i));
            put(1, &v, 4);
        } else {
            std::size_t n = 0;
            const char *const s = luaL_checklstring(l, i, &n);
            if (n > 7) return luaL_error(l, "%s takes the name of a text, 1 to 7 letters; for words of your own: text(\"%s\")", c.name, s);
            char name[8] = {};
            std::memcpy(name, s, n);
            put(0, name, 8);
        }
    }
    for (std::uint16_t i = 0; c.gives[i]; ++i) put(3, &i, 2);  // its results go into the thread's own values
    g_command = &c;
    return lua_yield(l, 0);
}

int find_command(lua_State *l) {  // __index of `game`
    static const auto *const known = [] {
        auto *const m = new std::unordered_map<std::string, int>;
        for (std::size_t i = 0; i < std::size(kCommands); ++i) m->emplace(kCommands[i].name, static_cast<int>(i));
        return m;
    }();
    const char *const name = luaL_checkstring(l, 2);
    int found = -1;
    {
        std::string low = name;
        for (char &ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (const auto it = known->find(low); it != known->end()) found = it->second;
    }
    if (found < 0) return luaL_error(l, "the game has no script command \"%s\"", name);
    lua_pushinteger(l, found);
    lua_pushcclosure(l, run_command, 1);
    lua_pushvalue(l, 2);
    lua_pushvalue(l, -2);
    lua_rawset(l, 1);
    return 1;
}

int do_wait(lua_State *l) {
    const lua_Number ms = luaL_optnumber(l, 1, 0);
    must_be_script(l);
    g_scripts[g_at].wakes = load(kTime) + static_cast<std::uint32_t>(std::clamp(ms, 0.0, 1e9));
    return lua_yield(l, 0);
}

int do_thread(lua_State *l) {
    luaL_checktype(l, 1, LUA_TFUNCTION);
    must_be_script(l);
    lua_State *const co = lua_newthread(l);
    const int kept = luaL_ref(l, LUA_REGISTRYINDEX);
    lua_pushvalue(l, 1);
    lua_xmove(l, co, 1);
    g_scripts.push_back({co, kept, g_scripts[g_at].mod, load(kTime)});
    return 0;
}

int do_print(lua_State *l) {
    const int n = lua_gettop(l);
    std::fprintf(stderr, "[mods] %s:", mod_of(l).id.c_str());
    for (int i = 1; i <= n; ++i) {
        std::fprintf(stderr, " %s", luaL_tolstring(l, i, nullptr));
        lua_pop(l, 1);
    }
    std::fprintf(stderr, "\n");
    return 0;
}

int button(lua_State *l, bool only_new) {
    const int n = luaL_checkoption(l, 1, nullptr, [] {
        static const char *names[std::size(kButtons) + 1] = {};
        for (std::size_t i = 0; i < std::size(kButtons); ++i) names[i] = kButtons[i];
        return names;
    }());
    std::int16_t now, before;
    std::memcpy(&now, ps2::g_ram + kPad + 2 * n, 2);
    std::memcpy(&before, ps2::g_ram + kPad + 40 + 2 * n, 2);
    if (n < 4) lua_pushinteger(l, now);  // a stick: -128 to 127
    else lua_pushboolean(l, now != 0 && !(only_new && before != 0));
    return 1;
}
int do_held(lua_State *l) { return button(l, false); }
int do_pressed(lua_State *l) { return button(l, true); }

// Runs what may throw; its reason becomes the script's error, raised when no C++ object is left that the jump would skip.
template <typename F>
int guarded(lua_State *l, F &&f) {
    try {
        return f();
    } catch (const std::exception &e) {
        lua_pushstring(l, e.what());
    }
    luaL_where(l, 1);
    lua_insert(l, -2);
    lua_concat(l, 2);
    return lua_error(l);
}

int do_text(lua_State *l) {
    const bool passing = lua_toboolean(l, 2) != 0;
    std::size_t n = 0;
    const char *const s = luaL_tolstring(l, 1, &n);
    return guarded(l, [&] {
        if (g_loading) throw std::runtime_error("the game does not run yet: this belongs into main.lua");
        const std::string name = words_name({s, n}, passing);
        lua_pushlstring(l, name.data(), name.size());
        return 1;
    });
}

int do_read_file(lua_State *l) {
    const char *const path = luaL_checkstring(l, 1);
    return guarded(l, [&] {
        const std::string data = read_game_file(path);
        lua_pushlstring(l, data.data(), data.size());
        return 1;
    });
}

int do_write_file(lua_State *l) {
    std::size_t n = 0;
    const char *const path = luaL_checkstring(l, 1), *const data = luaL_checklstring(l, 2, &n);
    if (!g_loading) return luaL_error(l, "the game has its files already: this belongs into data.lua");
    return guarded(l, [&] {
        write_game_file(path, {data, n});
        return 0;
    });
}

int do_set_text(lua_State *l) {
    const char *const key = luaL_checkstring(l, 1), *const words = luaL_checkstring(l, 2);
    if (!g_loading) return luaL_error(l, "the game has its texts already: this belongs into data.lua");
    return guarded(l, [&] {
        set_game_text(key, words);
        return 0;
    });
}

int do_mod_file(lua_State *l) {
    const char *const name = luaL_checkstring(l, 1);
    return guarded(l, [&] {
        if (std::strstr(name, "..")) throw std::runtime_error("a mod can only read its own files");
        const std::string data = read_whole_file(mod_of(l).path + "/" + name);
        lua_pushlstring(l, data.data(), data.size());
        return 1;
    });
}

// The PS2's memory, for what no command reaches
std::uint8_t *memory(lua_State *l, const char *&kind) {
    const lua_Integer at = luaL_checkinteger(l, 1);
    kind = luaL_optstring(l, 2, "u32");
    if (!std::strchr("uif", kind[0]) || (std::strcmp(kind + 1, "8") && std::strcmp(kind + 1, "16") && std::strcmp(kind + 1, "32")) || (kind[0] == 'f' && kind[1] != '3'))
        luaL_error(l, "\"%s\" is not one of u8 i8 u16 i16 u32 i32 f32", kind);
    if (at < 0x100000 || at > 0x2000000 - 4) luaL_error(l, "%p is outside the game's memory", reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)));
    return ps2::g_ram + at;
}

int do_peek(lua_State *l) {
    const char *kind;
    const std::uint8_t *const p = memory(l, kind);
    const int size = std::atoi(kind + 1) / 8;
    std::uint32_t v = 0;
    std::memcpy(&v, p, static_cast<std::size_t>(size));
    if (kind[0] == 'f') {
        float f;
        std::memcpy(&f, &v, 4);
        lua_pushnumber(l, f);
    } else if (kind[0] == 'i') {
        lua_pushinteger(l, static_cast<std::int32_t>(v << (32 - 8 * size)) >> (32 - 8 * size));
    } else {
        lua_pushinteger(l, v);
    }
    return 1;
}

int do_poke(lua_State *l) {
    const char *kind;
    std::uint8_t *const p = memory(l, kind);
    std::uint32_t v;
    if (kind[0] == 'f') {
        const auto f = static_cast<float>(luaL_checknumber(l, 3));
        std::memcpy(&v, &f, 4);
    } else {
        v = static_cast<std::uint32_t>(luaL_checkinteger(l, 3));
    }
    std::memcpy(p, &v, static_cast<std::size_t>(std::atoi(kind + 1) / 8));
    return 0;
}

// Called every million instructions: a script that never waits would stop the game.
void still_running(lua_State *l, lua_Debug *) {
    static const lua_State *last = nullptr;
    static std::uint32_t turn = 0;
    static int times = 0;
    times = last == l && turn == g_turns ? times + 1 : 0;
    last = l;
    turn = g_turns;
    if (times >= (g_loading ? 200 : 5)) luaL_error(l, "runs on and on: a loop needs a wait()");
}

lua_State *new_lua() {
    lua_State *const l = luaL_newstate();
    for (const luaL_Reg &lib : {luaL_Reg{"_G", luaopen_base}, {"coroutine", luaopen_coroutine}, {"table", luaopen_table}, {"string", luaopen_string}, {"math", luaopen_math}, {"utf8", luaopen_utf8}}) {
        luaL_requiref(l, lib.name, lib.func, 1);
        lua_pop(l, 1);
    }
    for (const char *const gone : {"dofile", "loadfile"}) {
        lua_pushnil(l);
        lua_setglobal(l, gone);
    }
    for (const luaL_Reg &f : {luaL_Reg{"wait", do_wait}, {"thread", do_thread}, {"print", do_print}, {"held", do_held}, {"pressed", do_pressed}, {"text", do_text}, {"read_file", do_read_file},
                              {"write_file", do_write_file}, {"set_text", do_set_text}, {"mod_file", do_mod_file}, {"peek", do_peek}, {"poke", do_poke}})
        lua_register(l, f.name, f.func);
    lua_newtable(l);
    lua_newtable(l);
    lua_pushcfunction(l, find_command);
    lua_setfield(l, -2, "__index");
    lua_setmetatable(l, -2);
    lua_setglobal(l, "game");
    if (luaL_dostring(l, kPrelude) != LUA_OK) std::fprintf(stderr, "[mods] %s\n", lua_tostring(l, -1));
    return l;
}

// A mod's file as a function on top of the stack, with globals of its own: mods do not see each other's.
bool load_script(lua_State *l, const Mod &mod, const char *file) {
    std::string source;
    try {
        source = read_whole_file(mod.path + "/" + file);
    } catch (const std::exception &e) {
        mod_trouble(mod, e.what());
        return false;
    }
    if (luaL_loadbufferx(l, source.data(), source.size(), (std::string("=") + file).c_str(), "t") != LUA_OK) {
        mod_trouble(mod, lua_tostring(l, -1));
        lua_pop(l, 1);
        return false;
    }
    lua_newtable(l);
    lua_newtable(l);
    lua_pushglobaltable(l);
    lua_setfield(l, -2, "__index");
    lua_setmetatable(l, -2);
    lua_setupvalue(l, -2, 1);
    return true;
}

void add_script(const Mod &mod) {
    lua_State *const co = lua_newthread(g_lua);
    const int kept = luaL_ref(g_lua, LUA_REGISTRYINDEX);
    lua_sethook(co, still_running, LUA_MASKCOUNT, 1000000);
    if (load_script(co, mod, "main.lua")) g_scripts.push_back({co, kept, &mod, load(kTime)});
}

void open_scripts() {
    const auto script = ps2::disc::find("DATA/MAIN.SCM");
    const std::uint32_t used = script ? script->size : 0;
    g_places = std::min((kOurs - kScripts - std::min(used, kOurs - kScripts)) / kWords, kMostWords);
    for (std::u16string &w : g_words) w.clear();
    g_lua = new_lua();
    for (const Mod &m : g_mods)
        if (std::FILE *f = std::fopen((m.path + "/main.lua").c_str(), "rb")) {
            std::fclose(f);
            add_script(m);
        }
    std::fprintf(stderr, "[mods] %zu scripts start\n", g_scripts.size());
}

void begin_turn() {
    if (g_mods.empty()) return;
    ++g_turns;
    if (g_starts_in >= 0) {
        if (!load(kPlayer)) return;
        if (g_starts_in-- > 0) return;
        open_scripts();
    }
    if (!g_lua) return;
    if (!g_troubles.empty()) {  // as a script that shows it in the game's own box
        lua_State *const co = lua_newthread(g_lua);
        const int kept = luaL_ref(g_lua, LUA_REGISTRYINDEX);
        lua_getglobal(co, "help");
        lua_pushstring(co, g_troubles.front().c_str());
        g_scripts.push_back({co, kept, nullptr, load(kTime)});
        g_troubles.erase(g_troubles.begin());
    }
    if (g_scripts.empty()) return;
    g_at = 0;
    g_command = nullptr;
    std::memset(ps2::g_ram + kOurs, 0, kThreadSize);
    std::memcpy(ps2::g_ram + kOurs + fName, "mods", 4);
    ps2::g_ram[kOurs + fActive] = 1;
    store(kOurs + fPointer, kCode - kScripts);
    const std::uint32_t first = load(kFirst);
    store(kOurs + fNext, first);
    if (first) store(first + fPrevious, kOurs);
    store(kFirst, kOurs);
}

void put_code(const std::uint8_t *code, std::size_t n) {
    std::memcpy(ps2::g_ram + kCode, code, n);
    store(kOurs + fPointer, kCode - kScripts);
    ps2::g_ram[kOurs + fAnswer] = 0;
}

void next_command() {
    int given = 0;
    bool goes_on = false;
    if (g_command && g_at < g_scripts.size()) {  // the game has just run it
        lua_State *const l = g_scripts[g_at].lua;
        if (g_command->asks) {
            lua_pushboolean(l, ps2::g_ram[kOurs + fAnswer] != 0);
            ++given;
        }
        for (std::uint32_t i = 0; g_command->gives[i]; ++i, ++given) {
            const std::uint32_t v = load(kOurs + fValues + 4 * i);
            float f;
            std::memcpy(&f, &v, 4);
            if (g_command->gives[i] == 'f') lua_pushnumber(l, f);
            else lua_pushinteger(l, static_cast<std::int32_t>(v));
        }
        goes_on = true;
    }
    g_command = nullptr;
    while (g_at < g_scripts.size()) {
        if (!goes_on && static_cast<std::int32_t>(load(kTime) - g_scripts[g_at].wakes) < 0) {
            ++g_at;
            continue;
        }
        goes_on = false;
        lua_State *const l = g_scripts[g_at].lua;
        int results = 0;
        // a function that was not called yet lies below its values
        const int status = lua_resume(l, nullptr, lua_status(l) == LUA_YIELD ? given : lua_gettop(l) - 1, &results);
        given = 0;
        if (status == LUA_YIELD) {
            lua_pop(l, results);
            if (g_command) return put_code(g_code.data(), g_code.size());
            ++g_at;  // it waits
            continue;
        }
        if (status != LUA_OK && g_scripts[g_at].mod) mod_trouble(*g_scripts[g_at].mod, lua_tostring(l, -1) ? lua_tostring(l, -1) : "an error without words");
        luaL_unref(g_lua, LUA_REGISTRYINDEX, g_scripts[g_at].kept);
        g_scripts.erase(g_scripts.begin() + static_cast<std::ptrdiff_t>(g_at));
    }
    // Nobody wants anything more: the thread waits like any other, which ends its turn, and leaves the list, so that no save game holds it.
    constexpr std::uint8_t wait[] = {0x01, 0x00, 0x04, 0x00};
    put_code(wait, sizeof wait);
    const std::uint32_t next = load(kOurs + fNext), previous = load(kOurs + fPrevious);
    if (previous) store(previous + fNext, next);
    else store(kFirst, next);
    if (next) store(next + fPrevious, previous);
}

}  // namespace

void mod_trouble(const Mod &mod, const char *what) {
    std::fprintf(stderr, "[mods] %s: error: %s\n", mod.id.c_str(), what);
    g_troubles.push_back("Mod " + mod.name + ": " + what);
}

void run_data_script(const Mod &mod) {
    g_loading = &mod;
    lua_State *const l = new_lua();
    lua_sethook(l, still_running, LUA_MASKCOUNT, 1000000);
    if (load_script(l, mod, "data.lua") && lua_pcall(l, 0, 0, 0) != LUA_OK) mod_trouble(mod, lua_tostring(l, -1) ? lua_tostring(l, -1) : "an error without words");
    lua_close(l);
    g_loading = nullptr;
}

void start_scripts(const std::vector<Mod> &mods) {
    g_mods = mods;
    restart_scripts();
}

void restart_scripts() {
    g_scripts.clear();
    g_command = nullptr;
    if (g_lua) lua_close(g_lua);
    g_lua = nullptr;
    g_starts_in = g_mods.empty() ? -1 : kSettle;
}

bool script_probe(std::uint32_t pc) {
    if (pc == kCommand) {
        if (ps2::g_cpu.r[16].w[0] == kOurs) next_command();
        return true;
    }
    if (pc == kLookup) {
        const auto *const name = reinterpret_cast<const char *>(ps2::g_ram) + (ps2::g_cpu.r[17].w[0] & 0x1FFFFFFu);
        if (std::memcmp(name, "MODTX", 5) == 0) ps2::g_cpu.r[2].d[0] = words_address(static_cast<std::uint32_t>(std::atoi(name + 5)));
        return true;
    }
    if (pc != kTurn) return false;
    begin_turn();
    return true;
}

}  // namespace port
