//! Mods: folders with a mod.ini, Lua scripts and files of their own. `check` and `index` need neither the game nor this repository, so that
//! the mods can live in one of their own; `test` plays the game with a mod.
use crate::{build_pc, cmake_path, exe, explore, iso, Options, Paths};
use anyhow::{bail, Context, Result};
use full_moon::ast::{self, Call, Expression, FunctionArgs, Index, Prefix, Suffix, Var};
use full_moon::tokenizer::{TokenReference, TokenType};
use full_moon::{visitors::Visitor, LuaVersion};
use sha2::{Digest, Sha256};
use std::collections::{BTreeMap, HashMap, HashSet};
use std::fmt::Write;
use std::fs;
use std::path::{Path, PathBuf};

const COMMANDS: &str = include_str!("../../port/commands.inc");
/// The names a script finds: Lua's own, and the ones port/script.cpp adds.
const BOTH: &[&str] = &[
    "_G", "_ENV", "_VERSION", "assert", "collectgarbage", "error", "getmetatable", "ipairs", "load", "next", "pairs", "pcall", "print",
    "rawequal", "rawget", "rawlen", "rawset", "select", "setmetatable", "tonumber", "tostring", "type", "warn", "xpcall", "coroutine",
    "math", "string", "table", "utf8", "self", "PLAYER", "read_file", "mod_file", "peek", "poke",
];
const MAIN: &[&str] = &["game", "wait", "thread", "held", "pressed", "text", "say", "help", "big", "draw_text", "load_model"];
const DATA: &[&str] = &["write_file", "set_text", "set_value"];
const BUTTONS: &[&str] = &[
    "leftx", "lefty", "rightx", "righty", "l1", "l2", "r1", "r2", "up", "down", "left", "right", "start", "select", "square", "triangle",
    "cross", "circle", "l3", "r3",
];
/// Whole files of these kinds are the game itself, or no part of a mod.
const REFUSED: &[&str] = &[
    "iso", "chd", "cue", "bin", "img", "dir", "elf", "irx", "nro", "nso", "ps2", "scm", "gxt", "pss", "vb", "sdt", "raw", "exe", "dll", "zip",
    "7z", "rar",
];
const MOST_BYTES: u64 = 32 << 20;
/// What a mod.ini holds, and how long it may be to fit on the launcher's page
const FIELDS: &[(&str, usize)] = &[("name", 32), ("version", 12), ("author", 32), ("about", 160)];

struct Command {
    code: &'static str,
    name: &'static str,
    takes: &'static str,
    gives: &'static str,
    asks: bool,
}

/// `C(0x00A5, create_car, "ifff", "i", 0)`
fn commands() -> impl Iterator<Item = Command> {
    COMMANDS.lines().filter_map(|line| {
        let mut f = line.strip_prefix("C(")?.strip_suffix(')')?.split(", ").map(|f| f.trim_matches('"'));
        Some(Command { code: f.next()?, name: f.next()?, takes: f.next()?, gives: f.next()?, asks: f.next()? == "1" })
    })
}

fn kinds(letters: &str) -> Vec<&'static str> {
    letters.chars().map(|c| if c == 'i' { "int" } else if c == 'f' { "float" } else { "text" }).collect()
}

/// What a script defines and uses. Lua finds a wrong name only when it gets there; here it is found without the game.
struct Reader {
    file: &'static str,
    takes: HashMap<&'static str, usize>,
    own: HashSet<String>,
    used: Vec<(String, usize)>,
    problems: Vec<String>,
}

fn word(token: &TokenReference) -> (String, usize) {
    let name = match token.token().token_type() {
        TokenType::Identifier { identifier } => identifier.to_string(),
        TokenType::StringLiteral { literal, .. } => literal.to_string(),
        _ => String::new(),
    };
    (name, token.token().start_position().line())
}

impl Reader {
    fn problem(&mut self, line: usize, what: &str) {
        self.problems.push(format!("{}:{line}: {what}", self.file));
    }

    fn own<'a>(&mut self, names: impl IntoIterator<Item = &'a TokenReference>) {
        self.own.extend(names.into_iter().map(|n| word(n).0));
    }

    /// `game.<name>` alone or called; `held("cross")`
    fn reach<'a>(&mut self, prefix: &Prefix, mut suffixes: impl Iterator<Item = &'a Suffix>) {
        let Prefix::Name(first) = prefix else { return };
        let (first, line) = word(first);
        let mut next = suffixes.next();
        let mut command = None;
        if let ("game", Some(Suffix::Index(Index::Dot { name, .. }))) = (first.as_str(), next) {
            let name = word(name).0.to_ascii_lowercase();
            command = self.takes.get(name.as_str()).copied();
            if command.is_none() {
                let near: Vec<&str> = self.takes.keys().filter(|k| k.contains(&name) || name.contains(**k)).copied().take(5).collect();
                let hint = if near.is_empty() { String::new() } else { format!(" (there is {})", near.join(", ")) };
                return self.problem(line, &format!("the game has no script command \"{name}\"{hint}"));
            }
            next = suffixes.next();
        }
        let Some(Suffix::Call(Call::AnonymousCall(arguments))) = next else { return };
        let (count, open, literal) = match arguments.as_ref() {
            FunctionArgs::Parentheses { arguments, .. } => {
                let last = arguments.last().map(|a| a.value());
                // a call or `...` at the end stands for any number of values
                let open = match last {
                    Some(Expression::FunctionCall(_)) => true,
                    Some(Expression::Symbol(s)) => s.token().to_string() == "...",
                    _ => false,
                };
                let literal = if let Some(Expression::String(s)) = arguments.first().map(|a| a.value()) { Some(word(s).0) } else { None };
                (arguments.len(), open, literal)
            }
            FunctionArgs::String(s) => (1, false, Some(word(s).0)),
            _ => (1, false, None),
        };
        if let Some(takes) = command {
            if if open { count - 1 > takes } else { count != takes } {
                self.problem(line, &format!("this command takes {takes} values, not {count}"));
            }
        } else if let ("held" | "pressed", Some(button)) = (first.as_str(), literal) {
            if !BUTTONS.contains(&button.as_str()) {
                self.problem(line, &format!("there is no button \"{button}\": {}", BUTTONS.join(" ")));
            }
        }
    }
}

impl Visitor for Reader {
    fn visit_prefix(&mut self, node: &Prefix) {
        if let Prefix::Name(name) = node {
            self.used.push(word(name));
        }
    }
    fn visit_var(&mut self, node: &Var) {
        if let Var::Name(name) = node {
            self.used.push(word(name));
        }
    }
    fn visit_function_call(&mut self, node: &ast::FunctionCall) {
        self.reach(node.prefix(), node.suffixes());
    }
    fn visit_var_expression(&mut self, node: &ast::VarExpression) {
        self.reach(node.prefix(), node.suffixes());
    }
    fn visit_assignment(&mut self, node: &ast::Assignment) {
        self.own(node.variables().iter().filter_map(|v| if let Var::Name(name) = v { Some(name) } else { None }));
    }
    fn visit_local_assignment(&mut self, node: &ast::LocalAssignment) {
        self.own(node.names());
    }
    fn visit_local_function(&mut self, node: &ast::LocalFunction) {
        self.own([node.name()]);
    }
    fn visit_function_declaration(&mut self, node: &ast::FunctionDeclaration) {
        self.own(node.name().names().iter().take(1));
    }
    fn visit_function_body(&mut self, node: &ast::FunctionBody) {
        self.own(node.parameters().iter().filter_map(|p| if let ast::Parameter::Name(name) = p { Some(name) } else { None }));
    }
    fn visit_generic_for(&mut self, node: &ast::GenericFor) {
        self.own(node.names());
    }
    fn visit_numeric_for(&mut self, node: &ast::NumericFor) {
        self.own([node.index_variable()]);
    }
}

fn check_lua(file: &'static str, code: &str) -> Vec<String> {
    let parsed = full_moon::parse_fallible(code, LuaVersion::lua54());
    if !parsed.errors().is_empty() {
        return parsed.errors().iter().map(|e| format!("{file}:{}: {}", e.range().0.line(), e.error_message())).collect();
    }
    let takes = commands().map(|c| (c.name, c.takes.len())).collect();
    let mut reader = Reader { file, takes, own: HashSet::new(), used: Vec::new(), problems: Vec::new() };
    reader.visit_ast(parsed.ast());
    let (here, elsewhere, other) = if file == "main.lua" { (MAIN, DATA, "data.lua") } else { (DATA, MAIN, "main.lua") };
    let mut told = HashSet::new();
    for (name, line) in std::mem::take(&mut reader.used) {
        let n = name.as_str();
        if BOTH.contains(&n) || here.contains(&n) || reader.own.contains(n) || !told.insert(name.clone()) {
            continue;
        }
        if elsewhere.contains(&n) {
            reader.problem(line, &format!("{n} works in {other} only"));
        } else {
            reader.problem(line, &format!("nothing defines \"{n}\""));
        }
    }
    reader.problems
}

pub struct Mod {
    id: String,
    about: BTreeMap<String, String>,
    files: Vec<(String, PathBuf)>,
}

fn files_in(folder: &Path, before: &str, files: &mut Vec<(String, PathBuf)>) -> Result<()> {
    for entry in fs::read_dir(folder).with_context(|| format!("cannot read {}", folder.display()))? {
        let entry = entry?;
        let name = format!("{before}{}", entry.file_name().to_string_lossy());
        if entry.file_type()?.is_dir() {
            files_in(&entry.path(), &format!("{name}/"), files)?;
        } else {
            files.push((name, entry.path()));
        }
    }
    files.sort();
    Ok(())
}

/// The mod in a folder and everything that is wrong with it.
fn read(folder: &Path) -> Result<(Mod, Vec<String>)> {
    let folder = fs::canonicalize(folder).with_context(|| format!("no folder {}", folder.display()))?;
    let id = folder.file_name().context("a mod needs a folder of its own")?.to_string_lossy().into_owned();
    let mut found = Mod { id, about: BTreeMap::new(), files: Vec::new() };
    let mut problems = Vec::new();
    if found.id.len() > 32 || !found.id.chars().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || c == '-') {
        problems.push("the folder's name: at most 32 of a-z, 0-9 and -".into());
    }
    files_in(&folder, "", &mut found.files)?;
    for line in fs::read_to_string(folder.join("mod.ini")).unwrap_or_default().lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let (key, value) = line.split_once('=').map_or((line, ""), |(k, v)| (k.trim(), v.trim()));
        if FIELDS.iter().all(|f| f.0 != key) {
            problems.push(format!("mod.ini: \"{key}\" is not one of name, version, author, about"));
        }
        found.about.insert(key.into(), value.into());
    }
    for &(field, most) in FIELDS {
        let value = found.about.get(field).map_or("", String::as_str);
        if value.is_empty() || value.len() > most || !value.is_ascii() {
            problems.push(format!("mod.ini: {field} = 1 to {most} plain letters (ASCII)"));
        }
    }
    let mut size = 0;
    for (name, path) in &found.files {
        size += fs::metadata(path)?.len();
        let extension = name.rsplit_once('.').map_or("", |(_, e)| e).to_ascii_lowercase();
        if REFUSED.contains(&extension.as_str()) {
            problems.push(format!("{name}: no .{extension} files: a mod holds nothing of the game and no programs"));
        }
        if !name.chars().all(|c| c.is_ascii_alphanumeric() || "._-/".contains(c)) {
            problems.push(format!("{name}: only a-z, 0-9, '.', '_' and '-' in the names of files"));
        }
        for script in ["main.lua", "data.lua"] {
            if name == script {
                match fs::read_to_string(path) {
                    Ok(code) => problems.extend(check_lua(script, &code)),
                    Err(e) => problems.push(format!("{name}: {e}")),
                }
            }
        }
    }
    if size > MOST_BYTES {
        problems.push(format!("{} MB of files; at most {} MB", size >> 20, MOST_BYTES >> 20));
    }
    if !found.files.iter().any(|(n, _)| n == "main.lua" || n == "data.lua" || n.starts_with("files/")) {
        problems.push("does nothing: it needs a main.lua, a data.lua or a folder files".into());
    }
    Ok((found, problems))
}

/// Every mod in `mods` below the current folder
fn all() -> Result<Vec<PathBuf>> {
    let mut folders: Vec<PathBuf> = fs::read_dir("mods").context("no folder \"mods\" here")?.filter_map(|e| Some(e.ok()?.path())).collect();
    folders.retain(|f| f.is_dir());
    folders.sort();
    Ok(folders)
}

fn check(folders: Vec<PathBuf>) -> Result<Vec<Mod>> {
    let folders = if folders.is_empty() { all()? } else { folders };
    let (mut mods, mut bad) = (Vec::new(), 0);
    for folder in folders {
        let (found, problems) = read(&folder)?;
        println!("{} {}", if problems.is_empty() { "ok   " } else { "wrong" }, found.id);
        for problem in &problems {
            println!("      {problem}");
        }
        for (name, _) in found.files.iter().filter(|(n, _)| n.starts_with("files/")) {
            println!("      {name} must be your own work, not a file of the game, changed or not");
        }
        bad += usize::from(!problems.is_empty());
        mods.push(found);
    }
    if bad > 0 {
        bail!("{bad} of {} mods cannot be used like this", mods.len());
    }
    Ok(mods)
}

/// What the launcher shows and downloads by: see port/download.cpp.
fn index(mods: &[Mod]) -> Result<String> {
    let mut out = String::from("# Made by `ecstasy mod index` from the folder mods. Do not edit.\n");
    for m in mods {
        writeln!(out, "[{}]", m.id)?;
        for (field, _) in FIELDS {
            writeln!(out, "{field} = {}", m.about[*field])?;
        }
        for (name, path) in &m.files {
            let data = fs::read(path)?;
            let hash: String = Sha256::digest(&data).iter().map(|b| format!("{b:02x}")).collect();
            writeln!(out, "file = {hash} {} {name}", data.len())?;
        }
    }
    Ok(out)
}

/// The game's texts, a line each: the name that `set_text` takes, and the words.
fn texts(gxt: &[u8]) -> Option<String> {
    let number = |at: usize| Some(u32::from_le_bytes(gxt.get(at..at + 4)?.try_into().ok()?) as usize);
    let table = number(16)?;
    let words = table + 16 + number(table + 4)?;
    let mut out = String::new();
    for entry in gxt.get(table + 8..words - 8)?.chunks_exact(12) {
        let name = entry[4..].split(|&b| b == 0).next()?;
        let at = words + u32::from_le_bytes(entry[..4].try_into().ok()?) as usize;
        let letters = gxt.get(at..)?.chunks_exact(2).map(|c| u16::from_le_bytes([c[0], c[1]])).take_while(|&c| c != 0);
        writeln!(out, "{} {}", String::from_utf8_lossy(name), char::decode_utf16(letters).map(|c| c.unwrap_or('?')).collect::<String>()).ok()?;
    }
    Some(out)
}

/// The PC build writes PPM pictures, which few programs can open.
fn png(ppm: &[u8]) -> Option<Vec<u8>> {
    let mut parts = ppm.strip_prefix(b"P6\n")?.splitn(4, u8::is_ascii_whitespace);
    let mut number = || std::str::from_utf8(parts.next()?).ok()?.parse::<u32>().ok();
    let (width, height, most) = (number()?, number()?, number()?);
    let pixels = parts.next()?;
    if most != 255 || width == 0 || pixels.len() != (width * height * 3) as usize {
        return None;
    }
    let mut packed = flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::default());
    for row in pixels.chunks(width as usize * 3) {
        std::io::Write::write_all(&mut packed, &[0]).and_then(|()| std::io::Write::write_all(&mut packed, row)).ok()?;
    }
    let head = [&width.to_be_bytes()[..], &height.to_be_bytes(), &[8, 2, 0, 0, 0]].concat();
    let mut out = b"\x89PNG\r\n\x1a\n".to_vec();
    for (name, data) in [(b"IHDR", head), (b"IDAT", packed.finish().ok()?), (b"IEND", Vec::new())] {
        let chunk = [&name[..], &data].concat();
        out.extend((data.len() as u32).to_be_bytes());
        out.extend(&chunk);
        out.extend(crc32fast::hash(&chunk).to_be_bytes());
    }
    Some(out)
}

/// With cross pressed until the first frame, a new game is in its first mission at the second: L1 passes it.
const SKIPPED: u32 = 3200;
const PASSED: u32 = 3260;
/// From here on the player stands where STAGE puts them.
const READY: u32 = 3600;
/// Runs beside the mods that are tested: out of the shooting of the first mission, into a street by day.
const STAGE: &str = "\
repeat wait(0) until pressed('l1')
wait(3000)
local x, y, z = 301.8, -176, 11
game.load_scene(x, y, z)
game.set_player_coordinates(PLAYER, x, y, z)
game.set_player_heading(PLAYER, 75)
game.set_camera_behind_player()
game.restore_camera_jumpcut()
game.set_time_of_day(12, 0)
game.force_weather_now(0)
game.release_weather()
game.clear_prints()
game.clear_this_print('M_PASSD')
";

/// Plays a new game with these mods, without a window: what they print and do wrong, and pictures.
fn test(paths: &Paths, options: &Options, folders: Vec<PathBuf>) -> Result<()> {
    let full = folders.iter().map(|f| Ok(cmake_path(&fs::canonicalize(f)?))).collect::<Result<Vec<_>>>()?.join(";");
    let mods = check(folders)?;
    let first = &mods.first().context("give the folder of a mod")?.id;
    build_pc(paths, options)?;
    let out = paths.work.join("modtest").join(first);
    if out.is_dir() {
        fs::remove_dir_all(&out)?;
    }
    fs::create_dir_all(&out)?;
    let frames = options.frames.unwrap_or(5400);
    println!("== a new game: {frames} frames, 60 a second; from {READY} on the player stands in a street by day");
    let stage = out.join("stage");
    fs::create_dir_all(&stage)?;
    fs::write(stage.join("main.lua"), STAGE)?;
    let full = format!("{full};{}", cmake_path(&stage));
    let log = fs::File::create(out.join("run.log"))?;
    let mut c = std::process::Command::new(paths.work.join("native").join(exe("ps2run")));
    c.arg(paths.program()?).args(["--disc", &explore::disc(paths)?, "--frames", &frames.to_string(), "--no-record"]);
    c.arg("--memcard").arg(out.join("card.ps2")).arg("--frames-dir").arg(&out).args(["--press", "300:start"]);
    for frame in (360..SKIPPED).step_by(explore::PRESS_EVERY) {
        c.arg("--press").arg(format!("{frame}:cross"));
    }
    c.arg("--press").arg(format!("{PASSED}:l1:10"));
    for frame in (READY..=frames).step_by(200) {
        c.arg("--frame-at").arg(frame.to_string());
    }
    for press in &options.presses {
        c.arg("--press").arg(press);
    }
    let status = c.env("PS2_MODS", full).stdin(std::process::Stdio::null()).stdout(log.try_clone()?).stderr(log).status().context("cannot start the PC build")?;
    let log = String::from_utf8_lossy(&fs::read(out.join("run.log"))?).into_owned();
    let lines: Vec<&str> = log.lines().filter(|l| l.starts_with("[mods]")).collect();
    for line in lines.iter().take(200) {
        println!("   {line}");
    }
    for entry in fs::read_dir(&out)? {
        let path = entry?.path();
        if path.extension().is_some_and(|e| e == "ppm") {
            fs::write(path.with_extension("png"), png(&fs::read(&path)?).context("not a picture")?)?;
            fs::remove_file(path)?;
        }
    }
    println!("   pictures and the whole log: {}", out.display());
    if !status.success() || log.contains("[ee] halted: ") && !log.contains("stopped after") {
        bail!("the game stopped ({status})");
    }
    if lines.iter().any(|l| l.contains(": error: ")) {
        bail!("the mod has errors");
    }
    Ok(())
}

pub fn run(words: &[String], options: &Options) -> Result<()> {
    let folders = || words.iter().skip(1).map(PathBuf::from).collect::<Vec<_>>();
    match words.first().map_or("", String::as_str) {
        "check" => check(folders()).map(|_| ()),
        "index" => {
            fs::write("index.txt", index(&check(Vec::new())?)?)?;
            println!("wrote index.txt");
            Ok(())
        }
        "commands" => {
            for c in commands() {
                let gives = [if c.asks { vec!["yes/no"] } else { vec![] }, kinds(c.gives)].concat();
                let arrow = if gives.is_empty() { "" } else { " -> " };
                println!("{} {}({}){arrow}{}", c.code.trim_start_matches("0x"), c.name, kinds(c.takes).join(", "), gives.join(", "));
            }
            Ok(())
        }
        "test" => test(&Paths::find()?, options, folders()),
        "disc" => {
            let mut disc = iso::Iso::open(Path::new(&explore::disc(&Paths::find()?)?))?;
            let path = words.get(1).map_or("", String::as_str);
            if let Some(names) = disc.list(path)? {
                println!("{}", names.join("\n"));
            } else if path.to_ascii_uppercase().ends_with(".GXT") {
                print!("{}", texts(&disc.read(path)?).context("not laid out as expected")?);
            } else {
                std::io::Write::write_all(&mut std::io::stdout(), &disc.read(path)?)?;
            }
            Ok(())
        }
        other => bail!("there is no `mod {other}`: check, index, commands, test or disc"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn knows_the_commands() {
        let car = commands().find(|c| c.name == "create_car").unwrap();
        assert_eq!((car.code, car.takes, car.gives, car.asks), ("0x00A5", "ifff", "i", false));
        assert_eq!(commands().count(), COMMANDS.lines().filter(|l| l.starts_with("C(")).count());
    }

    #[test]
    fn finds_what_is_wrong_in_a_script() {
        let good = "local x, y, z = game.get_player_coordinates(PLAYER)\nfunction near(a) return a < x end\nwhile true do\n  if pressed('l1') then \
                    game.create_car(130, game.get_player_coordinates(PLAYER)) end\n  for i, v in ipairs({y, z}) do print(i, v, near(v)) end\n  wait(0)\nend\n";
        assert_eq!(check_lua("main.lua", good), Vec::<String>::new());
        let wrong = |code: &str, line: &str| {
            let found = check_lua("main.lua", code);
            assert!(found.len() == 1 && found[0].starts_with(line), "{code}: {found:?}");
        };
        wrong("wait(0)\ngame.create_car(1)", "main.lua:2: this command takes 4");
        wrong("game.make_car(1)", "main.lua:1: the game has no");
        wrong("held('jump')", "main.lua:1: there is no button");
        wrong("os.exit()", "main.lua:1: nothing defines \"os\"");
        wrong("set_text('A', 'b')", "main.lua:1: set_text works in data.lua only");
        wrong("if x then", "main.lua:1: ");
    }

    #[test]
    fn makes_a_png() {
        let png = png(b"P6\n2 1\n255\n\x20\x0a\x01\x02\x03\x04").unwrap();
        assert!(png.starts_with(b"\x89PNG") && png.ends_with(b"IEND\xae\x42\x60\x82"));
        assert!(super::png(b"P6\n2 2\n255\n123").is_none());
    }
}
