//! ecstasy: builds a Nintendo Switch homebrew from a PS2 disc image you own, on your own machine.
mod explore;
mod fetch;
mod guard;
mod iso;
mod mods;
mod profile;
mod seeds;

use anyhow::{bail, Context, Result};
use std::env;
use std::fs;
use std::io::{BufRead, BufReader, IsTerminal, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::Instant;

const USAGE: &str = "\
usage: ecstasy <command> [options]

  doctor             check that the tools the build needs are installed
  setup              fetch ps22switch and the PC libraries (pinned, checksums verified)
  build <disc.iso>   everything: translate, explore, build the .nro, package it
  translate <iso>    only translate the game's code to C++
  explore            run the PC build headless to find code and vector programs
  nro                only build the .nro from what is already translated
  package <iso>      only make the SD card folder
  profile <folder>   take the counts a recording .nro wrote (switch/ecstasy/pgo on the SD card) for the next build
  guard              check that the repository holds no game files

for mods (check, index and commands work in any folder, without the game):
  mod check [folder] what is wrong with a mod, or with all in the folder mods
  mod test <folder>  play a new game with a mod (or several), without a window: what it prints, its errors, pictures
  mod disc [path]    print a file of your disc, like DATA/HANDLING.CFG or TEXT/AMERICAN.GXT, or list a folder
  mod commands       all commands of the game's scripts, with the values they take and give
  mod index          write index.txt, the list the launcher downloads mods by

options:
  --jobs N           compilers to run side by side (default: all cores but one)
  --rounds N         exploring rounds at most (default 6)
  --frames N         frames per exploring run (default 3600) or mod test (default 5400)
  --press F:BUTTON   with mod test: press a button at frame F, F:BUTTON:N for N frames; can be given many times
  --copy-disc        copy the disc image into the SD card folder
  --record           with nro and package: the .nro that records a profile, slower than the normal one
";

pub struct Paths {
    pub root: PathBuf,
    pub vendor: PathBuf,
    pub toolchain: PathBuf,
    pub work: PathBuf,
    pub generated: PathBuf,
    pub game: PathBuf,
}

impl Paths {
    fn find() -> Result<Self> {
        let mut root = env::current_dir()?;
        while !root.join("cmake/switch-toolchain.cmake").is_file() {
            if !root.pop() {
                bail!("run this inside the repository");
            }
        }
        Ok(Self {
            vendor: root.join("vendor/ps22switch"),
            toolchain: root.join("toolchain"),
            work: root.join("work"),
            generated: root.join("work/gen"),
            game: root.join("work/game"),
            root,
        })
    }

    /// The game's boot program, extracted by `translate`.
    pub fn program(&self) -> Result<PathBuf> {
        let name = fs::read_to_string(self.game.join("boot.txt")).context("nothing translated yet: run `ecstasy translate <disc.iso>`")?;
        Ok(self.game.join("disc").join(name.trim()))
    }
}

pub struct Options {
    pub jobs: usize,
    pub rounds: u32,
    pub frames: Option<u32>,
    pub presses: Vec<String>,
    pub copy_disc: bool,
    pub record: bool,
}

/// Forward slashes: CMake reads a backslash as an escape.
pub fn cmake_path(path: &Path) -> String {
    path.display().to_string().trim_start_matches(r"\\?\").replace('\\', "/")
}

pub fn exe(name: &str) -> String {
    format!("{name}{}", env::consts::EXE_SUFFIX)
}

/// Runs a command with its output in work/log/<log>.log; a failure shows the errors in it.
pub fn run(paths: &Paths, log: &str, command: &mut Command) -> Result<()> {
    let dir = paths.work.join("log");
    fs::create_dir_all(&dir)?;
    let file = dir.join(format!("{log}.log"));
    let out = fs::File::create(&file)?;
    let status = command
        .stdout(out.try_clone()?)
        .stderr(out)
        .status()
        .with_context(|| format!("cannot start {}", command.get_program().to_string_lossy()))?;
    if status.success() {
        return Ok(());
    }
    let text = String::from_utf8_lossy(&fs::read(&file)?).into_owned();
    let errors: Vec<&str> = text.lines().filter(|l| l.contains("error") || l.contains("Error")).take(15).collect();
    let shown = if errors.is_empty() { text.lines().rev().take(15).collect::<Vec<_>>().into_iter().rev().collect() } else { errors };
    bail!("{log} failed ({status}); full log: {}\n{}", file.display(), shown.join("\n"))
}

/// Like `run`, for ninja: shows how far it is, so a long build is not mistaken for a stuck one.
pub fn run_ninja(paths: &Paths, log: &str, command: &mut Command) -> Result<()> {
    let dir = paths.work.join("log");
    fs::create_dir_all(&dir)?;
    let path = dir.join(format!("{log}.log"));
    let mut file = fs::File::create(&path)?;
    let start = Instant::now();
    let mut child = command.stdout(Stdio::piped()).stderr(file.try_clone()?).spawn().context("cannot start ninja")?;
    let (live, mut shown) = (std::io::stdout().is_terminal(), 0);
    for line in BufReader::new(child.stdout.take().context("ninja has no output")?).split(b'\n') {
        let line = line?;
        file.write_all(&line)?;
        file.write_all(b"\n")?;
        let text = String::from_utf8_lossy(&line);
        let Some((done, total)) = progress(&text) else { continue };
        let tenth = done * 10 / total;
        if live {
            print!("\r   {done} of {total}, {} s  ", start.elapsed().as_secs());
            std::io::stdout().flush()?;
        } else if tenth > shown {
            println!("   {done} of {total}, {} s", start.elapsed().as_secs());
            shown = tenth;
        }
    }
    if live {
        println!();
    }
    let status = child.wait()?;
    if status.success() {
        return Ok(());
    }
    let text = String::from_utf8_lossy(&fs::read(&path)?).into_owned();
    let errors: Vec<&str> = text.lines().filter(|l| l.contains("error") || l.starts_with("FAILED")).take(15).collect();
    bail!("{log} failed ({status}); full log: {}\n{}", path.display(), errors.join("\n"))
}

/// `[12/240] Building ...` gives (12, 240).
fn progress(line: &str) -> Option<(usize, usize)> {
    let (done, total) = line.strip_prefix('[')?.split_once(']')?.0.split_once('/')?;
    Some((done.parse().ok()?, total.parse().ok().filter(|&t| t > 0)?))
}

fn on_path(name: &str) -> Option<PathBuf> {
    // msys2's own cmake and git write /c/... paths, which the Windows compilers do not understand
    let msys = |p: &Path| cfg!(windows) && cmake_path(p).to_ascii_lowercase().contains("/usr/bin/");
    let path = env::var_os("PATH")?;
    // a stray quote in one entry makes split_paths swallow every entry behind it, and Windows itself does not mind the quote
    let dirs: Vec<PathBuf> = if cfg!(windows) {
        path.to_string_lossy().split(';').map(|d| PathBuf::from(d.replace('"', ""))).collect()
    } else {
        env::split_paths(&path).collect()
    };
    dirs.into_iter().filter(|d| !d.as_os_str().is_empty()).map(|d| d.join(exe(name))).find(|p| p.is_file() && !msys(p))
}

fn devkitpro() -> Result<PathBuf> {
    // msys2 shells hold /opt/devkitpro, which means nothing to a Windows program: the usual folder is tried too
    let candidates = env::var_os("DEVKITPRO").map(PathBuf::from).into_iter().chain(["C:/devkitPro", "/opt/devkitpro"].map(PathBuf::from));
    for dir in candidates {
        if ["cmake/Switch.cmake", "libnx/lib/libdeko3d.a", "portlibs/switch/lib/libmbedtls.a"].iter().all(|f| dir.join(f).is_file()) {
            return Ok(dir);
        }
    }
    bail!("devkitPro with libnx, deko3d and mbedtls not found: install the switch-dev group, switch-sdl2 and switch-mbedtls (https://devkitpro.org), then set DEVKITPRO")
}

/// The clang that builds the PC side: the fetched one on Windows, the system's elsewhere.
fn clang(paths: &Paths) -> Result<PathBuf> {
    if cfg!(windows) {
        return Ok(paths.toolchain.join("llvm-mingw").join(fetch::LLVM_MINGW_DIR).join("bin/clang++.exe"));
    }
    let versioned = (17..=30).rev().map(|v| format!("clang++-{v}"));
    versioned.chain(["clang++".to_string()]).find_map(|n| on_path(&n)).context("clang++ not found: install clang")
}

fn cmake(source: &Path, build: &Path, defines: &[String]) -> Result<Command> {
    let cmake = on_path("cmake").context("cmake not found")?;
    let ninja = on_path("ninja").context("ninja not found")?;
    let mut c = Command::new(cmake);
    c.args(["-G", "Ninja"]).arg(format!("-DCMAKE_MAKE_PROGRAM={}", cmake_path(&ninja)));
    c.arg("-S").arg(cmake_path(source)).arg("-B").arg(cmake_path(build)).args(defines);
    Ok(c)
}

fn ninja(build: &Path, jobs: usize, targets: &[&str]) -> Result<Command> {
    let mut c = Command::new(on_path("ninja").context("ninja not found")?);
    c.arg("-C").arg(cmake_path(build)).arg(format!("-j{jobs}")).args(targets);
    Ok(c)
}

fn doctor(paths: &Paths) -> Result<()> {
    let mut missing = 0;
    let mut say = |name: &str, found: Result<PathBuf>| match found {
        Ok(p) => println!("  ok       {name}: {}", p.display()),
        Err(e) => {
            missing += 1;
            println!("  missing  {name}: {e}");
        }
    };
    for tool in ["git", "cmake", "ninja"] {
        say(tool, on_path(tool).context("install it and put it on the PATH"));
    }
    say("devkitPro", devkitpro());
    if !cfg!(windows) {
        say("clang++", clang(paths));
        say("SDL2", on_path("sdl2-config").context("install the SDL2 development package"));
    }
    if missing > 0 {
        bail!("{missing} missing");
    }
    Ok(())
}

fn setup(paths: &Paths) -> Result<()> {
    println!("== tools");
    fs::create_dir_all(&paths.toolchain)?;
    if !paths.vendor.join(".git").exists() {
        fs::create_dir_all(&paths.vendor)?;
        let git = |args: &[&str]| run(paths, "git", Command::new("git").args(args).current_dir(&paths.vendor));
        println!("   fetching ps22switch");
        git(&["init", "-q"])?;
        git(&["config", "core.autocrlf", "false"])?;
        git(&["fetch", "-q", "--depth", "1", fetch::PS22SWITCH_URL, fetch::PS22SWITCH_COMMIT])?;
        git(&["checkout", "-q", "--detach", "FETCH_HEAD"])?;
    }
    apply_patches(paths)?;
    let third_party = paths.vendor.join("third_party");
    fetch::install(&fetch::LUA, &paths.toolchain)?;
    fetch::install(&fetch::wgpu()?, &paths.toolchain)?;
    fetch::copy_tree(&paths.toolchain.join("wgpu"), &third_party.join("wgpu-native"))?;
    if cfg!(windows) {
        fetch::install(&fetch::LLVM_MINGW, &paths.toolchain)?;
        fetch::install(&fetch::SDL2_MINGW, &paths.toolchain)?;
        fetch::copy_tree(&paths.toolchain.join("sdl2").join(fetch::SDL2_MINGW_DIR), &third_party.join("sdl2"))?;
    }
    Ok(())
}

/// Applies patches/*.patch in order. They build on each other, so the last one that can be taken back tells how many are in the tree already.
fn apply_patches(paths: &Paths) -> Result<()> {
    let mut patches: Vec<PathBuf> = fs::read_dir(paths.root.join("patches"))?.filter_map(|e| Some(e.ok()?.path())).collect();
    patches.retain(|p| p.extension().is_some_and(|e| e == "patch"));
    patches.sort();
    let git = |patch: &Path, args: &[&str]| -> Result<bool> {
        Ok(Command::new("git").arg("apply").args(args).arg(patch).current_dir(&paths.vendor).output()?.status.success())
    };
    let mut done = patches.len();
    while done > 0 && !git(&patches[done - 1], &["--check", "--reverse"])? {
        done -= 1;
    }
    for patch in &patches[done..] {
        if !git(patch, &["--whitespace=nowarn"])? {
            bail!("{} does not apply to vendor/ps22switch (delete that folder to start from a fresh copy)", patch.display());
        }
        println!("   applied {}", patch.file_name().unwrap_or_default().to_string_lossy());
    }
    Ok(())
}

fn pc_defines(paths: &Paths) -> Result<Vec<String>> {
    let clang = clang(paths)?;
    let macros = Command::new(&clang).args(["-march=native", "-dM", "-E", "-x", "c++", "-"]).stdin(Stdio::null()).output()?;
    // -ffp-contract=off: a fused multiply-add rounds once where the PS2 rounds twice
    let avx2 = String::from_utf8_lossy(&macros.stdout).contains("#define __AVX2__ 1");
    let flags = if avx2 { "-mavx2 -ffp-contract=off" } else { "-ffp-contract=off" };
    Ok(vec![
        "-DCMAKE_BUILD_TYPE=Release".into(),
        format!("-DCMAKE_CXX_COMPILER={}", cmake_path(&clang)),
        format!("-DCMAKE_CXX_FLAGS={flags}"),
        "-DPS2_REQUIRE_SDL2=ON".into(),
    ])
}

/// The translator tools and the PC runtime, in one build folder.
fn build_tools(paths: &Paths, options: &Options) -> Result<()> {
    let build = paths.work.join("rt");
    run(paths, "tools-configure", &mut cmake(&paths.vendor, &build, &pc_defines(paths)?)?)?;
    run_ninja(paths, "tools-build", &mut ninja(&build, options.jobs, &["eerecomp", "vurecomp", "ps2runtime"])?)
}

/// The mod's check of a save reads at most 8 blocks and its saves have 9, so it refused all of them, on a PS2 too. Room for 16 here;
/// the check still ends with the last byte. The instructions around the limit tell that it is the right place.
fn repair_save_check(program: &mut [u8]) -> bool {
    let code = |limit: u32| [0x2C41_0005, 0x1420_0003, 0x2A22_0000 | limit, 0x1440_FFA0].map(u32::to_le_bytes).concat();
    let Some(at) = program.windows(16).position(|w| w == code(8)) else { return false };
    program[at..at + 16].copy_from_slice(&code(16));
    true
}

fn translate(paths: &Paths, options: &Options, disc: &Path) -> Result<()> {
    println!("== translating");
    let mut iso = iso::Iso::open(disc)?;
    let boot = iso::boot_program(&String::from_utf8_lossy(&iso.read("SYSTEM.CNF")?))?;
    fs::create_dir_all(paths.game.join("disc"))?;
    let mut program = iso.read(&boot)?;
    if !repair_save_check(&mut program) {
        println!("   the save check to repair is not in this program: saves made in the game may not load");
    }
    fs::write(paths.game.join("disc").join(&boot), program)?;
    fs::write(paths.game.join("boot.txt"), &boot)?;
    fs::write(paths.game.join("iso.txt"), cmake_path(&fs::canonicalize(disc)?))?;
    println!("   boots {boot}");
    let found = seeds::start_up_tables(&fs::read(paths.program()?)?)?;
    explore::add_entries(&paths.game.join("entries.txt"), found.iter().map(|a| format!("{a:x}")))?;
    build_tools(paths, options)?;
    eerecomp(paths)
}

pub fn eerecomp(paths: &Paths) -> Result<()> {
    fs::create_dir_all(&paths.generated)?;
    let (entries, sites) = (paths.game.join("entries.txt"), paths.game.join("sites.txt"));
    for file in [&entries, &sites] {
        if !file.exists() {
            fs::write(file, "")?;
        }
    }
    let mut c = Command::new(paths.work.join("rt").join(exe("eerecomp")));
    c.arg(paths.program()?).arg("--entries").arg(entries).arg("--host-pointers").arg("--hardware-sites").arg(sites);
    c.arg("--probes").arg(paths.root.join("config/probes.txt")).arg("--out").arg(&paths.generated);
    run(paths, "eerecomp", &mut c)?;
    let log = fs::read_to_string(paths.work.join("log/eerecomp.log"))?;
    for line in log.lines().filter(|l| l.starts_with("code ")) {
        println!("   {line}");
    }
    Ok(())
}

/// Vector unit programs the exploring runs recorded, as C++.
pub fn vurecomp(paths: &Paths) -> Result<()> {
    for dir in ["vu0", "vu1"] {
        fs::create_dir_all(paths.game.join(dir))?;
    }
    let mut c = Command::new(paths.work.join("rt").join(exe("vurecomp")));
    c.arg(paths.game.join("vu1")).arg(&paths.generated).arg("--vu0-dir").arg(paths.game.join("vu0"));
    c.arg("--elf").arg(paths.program()?).arg("--fp-exact").arg(paths.vendor.join("recomp/vu_exact_keys.txt"));
    run(paths, "vurecomp", &mut c)?;
    let log = fs::read_to_string(paths.work.join("log/vurecomp.log"))?;
    println!("   {}", log.lines().last().unwrap_or("no vector programs"));
    Ok(())
}

pub fn build_pc(paths: &Paths, options: &Options) -> Result<()> {
    let build = paths.work.join("native");
    let mut defines = pc_defines(paths)?;
    defines.push(format!("-DPS2_GENERATED={}", cmake_path(&paths.generated)));
    defines.push(format!("-DPS2_RUNTIME_LIB={}", cmake_path(&paths.work.join("rt/libps2runtime.a"))));
    defines.push(format!("-DPS2_PORT={}", cmake_path(&paths.root.join("port"))));
    run(paths, "pc-configure", &mut cmake(&paths.vendor, &build, &defines)?)?;
    run_ninja(paths, "pc-build", &mut ninja(&build, options.jobs, &["ps2run"])?)
}

fn switch_build(paths: &Paths, options: &Options) -> PathBuf {
    paths.work.join(if options.record { "switch-pgo" } else { "switch" })
}

fn build_nro(paths: &Paths, options: &Options) -> Result<()> {
    let build = switch_build(paths, options);
    let guided = profile::stored(&paths.work).filter(|_| !options.record);
    let (mode, counts) = match &guided {
        Some(folder) => ("USE", cmake_path(folder)),
        None => (if options.record { "GENERATE" } else { "OFF" }, String::new()),
    };
    println!("== building the .nro{}", if options.record { " that records a profile" } else if guided.is_some() { " with the recorded profile" } else { "" });
    let devkitpro = devkitpro()?;
    let defines = [
        format!("-DCMAKE_TOOLCHAIN_FILE={}", cmake_path(&paths.root.join("cmake/switch-toolchain.cmake"))),
        "-DCMAKE_BUILD_TYPE=Release".into(),
        format!("-DPS2_GENERATED={}", cmake_path(&paths.generated)),
        "-DPS2_DEKO3D_RENDER=ON".into(),
        format!("-DPS2_PORT={}", cmake_path(&paths.root.join("port"))),
        "-DPS2_GAME_OPT=-g0".into(),  // debug information nobody reads, a third of the compile time
        format!("-DPS2_SWITCH_PGO={mode}"),
        format!("-DPS2_PGO_DIR={counts}"),
        format!("-DSWITCH_ICON={}", cmake_path(&paths.root.join("assets/icon.jpg"))),
        "-DSWITCH_TITLE=Ecstasy".into(),
        "-DSWITCH_AUTHOR=Ecstasy".into(),
        format!("-DSWITCH_VERSION={}", env!("CARGO_PKG_VERSION")),
    ];
    run(paths, "switch-configure", cmake(&paths.vendor, &build, &defines)?.env("DEVKITPRO", &devkitpro))?;
    run_ninja(paths, "switch-build", ninja(&build, options.jobs, &["ps2run_nro"])?.env("DEVKITPRO", &devkitpro))?;
    let nro = build.join("ps2run.nro");
    println!("   {} ({} MB)", nro.display(), fs::metadata(&nro)?.len() >> 20);
    Ok(())
}

fn package(paths: &Paths, options: &Options, disc: &Path) -> Result<()> {
    println!("== SD card folder");
    let program = paths.program()?;
    let name = program.file_name().context("no boot program")?.to_string_lossy().into_owned();
    let folder = paths.root.join("out/switch/ecstasy");
    fs::create_dir_all(folder.join("disc"))?;
    fs::copy(switch_build(paths, options).join("ps2run.nro"), folder.join("ecstasy.nro"))?;
    fs::copy(&program, folder.join("disc").join(&name))?;
    let settings = fs::read_to_string(paths.root.join("config/launch.txt"))?;
    fs::write(folder.join("launch.txt"), format!("disc/{name}\n--disc\ndisc.iso\n--memcard\necstasy.ps2\n{}", settings.replace('\r', "")))?;
    let target = folder.join("disc.iso");
    let size = fs::metadata(disc)?.len();
    if options.copy_disc && !fs::metadata(&target).is_ok_and(|m| m.len() == size) {
        println!("   copying the disc image ({} MB)", size >> 20);
        fs::copy(disc, &target)?;
    }
    println!("   {}", folder.display());
    if !target.exists() {
        println!("   put your disc image in that folder as disc.iso (or run again with --copy-disc)");
    }
    println!("   copy out/switch to the root of the SD card and start ecstasy.nro with title takeover (hold R while starting a game)");
    Ok(())
}

fn main() -> Result<()> {
    let cores = std::thread::available_parallelism().map_or(4, |n| n.get());
    let mut options = Options { jobs: cores.saturating_sub(1).max(1), rounds: 6, frames: None, presses: Vec::new(), copy_disc: false, record: false };
    let mut words = Vec::new();
    let mut args = env::args().skip(1);
    while let Some(arg) = args.next() {
        let mut number = || -> Result<u32> { args.next().and_then(|v| v.parse().ok()).filter(|&n| n > 0).with_context(|| format!("{arg} needs a number")) };
        match arg.as_str() {
            "--jobs" => options.jobs = number()? as usize,
            "--rounds" => options.rounds = number()?,
            "--frames" => options.frames = Some(number()?),
            "--press" => options.presses.push(args.next().context("--press needs FRAME:BUTTON")?),
            "--copy-disc" => options.copy_disc = true,
            "--record" => options.record = true,
            "-h" | "--help" => words.insert(0, "help".to_string()),
            _ if arg.starts_with('-') => bail!("unknown option {arg}\n\n{USAGE}"),
            _ => words.push(arg),
        }
    }
    let command = words.first().map_or("help", String::as_str);
    if command == "help" {
        print!("{USAGE}");
        return Ok(());
    }
    if command == "mod" {
        return mods::run(&words[1..], &options);
    }
    let disc = || words.get(1).map(PathBuf::from).context("give the path of your disc image");
    let paths = Paths::find()?;
    match command {
        "doctor" => doctor(&paths),
        "guard" => guard::check(&paths.root),
        "setup" => setup(&paths),
        "translate" => setup(&paths).and_then(|()| translate(&paths, &options, &disc()?)),
        "explore" => explore::explore(&paths, &options),
        "nro" => build_nro(&paths, &options),
        "profile" => profile::import(&paths.work, &words.get(1).map(PathBuf::from).context("give the pgo folder the recording .nro wrote")?),
        "package" => package(&paths, &options, &disc()?),
        "build" => {
            let disc = disc()?;
            doctor(&paths)?;
            setup(&paths)?;
            translate(&paths, &options, &disc)?;
            explore::explore(&paths, &options)?;
            build_nro(&paths, &options)?;
            package(&paths, &options, &disc)
        }
        _ => bail!("unknown command {command}\n\n{USAGE}"),
    }
}

#[cfg(test)]
mod tests {
    use super::{progress, repair_save_check};

    #[test]
    fn reads_ninja_progress() {
        assert_eq!(progress("[12/240] Building CXX object a.o"), Some((12, 240)));
        assert_eq!(progress("warning: [x/y]"), None);
        assert_eq!(progress("[0/0] nothing"), None);
    }

    #[test]
    fn repairs_the_save_check_once() {
        let mut program = [0u32, 0x2C41_0005, 0x1420_0003, 0x2A22_0008, 0x1440_FFA0, 0].map(u32::to_le_bytes).concat();
        assert!(repair_save_check(&mut program));
        assert_eq!(program[12..16], 0x2A22_0010u32.to_le_bytes());
        assert!(!repair_save_check(&mut program));
    }
}
