//! Runs the PC build headless to find what the static pass cannot see: entry points reached only through computed jumps, the vector
//! unit programs the game uploads, and the loads and stores that reach a device or a mirror of memory instead of memory itself. The
//! Switch has no compiler, so everything has to be found here.
use crate::{build_pc, eerecomp, exe, vurecomp, Options, Paths};
use anyhow::{Context, Result};
use std::collections::BTreeSet;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};

/// Runs with different input see different code; they do not depend on each other, so they run side by side.
const ROUTES: &[(&str, &[&str])] = &[
    ("confirm", &["cross"]),
    ("mixed", &["cross", "triangle", "cross", "square", "cross", "r1", "cross", "circle", "cross", "left", "cross", "l1", "cross", "right"]),
];
/// Frames between two buttons: a second. Cross skips the films and cutscenes, so the runs reach gameplay.
pub const PRESS_EVERY: usize = 60;

struct Run {
    name: &'static str,
    dir: PathBuf,
    child: Child,
}

/// `name:HEX` or `HEX`, in the one spelling both files are compared by.
fn token(text: &str) -> Option<String> {
    let (module, address) = text.rsplit_once(':').map_or(("", text), |(m, a)| (m, a));
    let address = u32::from_str_radix(address.trim_start_matches("0x"), 16).ok()?;
    Some(if module.is_empty() { format!("{address:x}") } else { format!("{module}:{address:x}") })
}

fn tokens(path: &Path) -> BTreeSet<String> {
    fs::read_to_string(path).unwrap_or_default().split_whitespace().filter_map(token).collect()
}

/// Adds entry points to the list eerecomp starts from; returns how many were new.
pub fn add_entries(file: &Path, new: impl IntoIterator<Item = String>) -> Result<usize> {
    let mut known = tokens(file);
    let before = known.len();
    known.extend(new);
    let added = known.len() - before;
    if added > 0 {
        fs::write(file, known.into_iter().collect::<Vec<_>>().join("\n") + "\n")?;
    }
    Ok(added)
}

/// The disc image `translate` was given.
pub fn disc(paths: &Paths) -> Result<String> {
    let disc = fs::read_to_string(paths.game.join("iso.txt")).context("nothing translated yet: run `ecstasy translate <disc.iso>`")?;
    Ok(disc.trim().into())
}

fn start(paths: &Paths, options: &Options, disc: &str, name: &'static str, buttons: &[&str]) -> Result<Run> {
    let dir = paths.game.join("runs").join(name);
    for sub in ["vu0", "vu1", "shots"] {
        fs::create_dir_all(dir.join(sub))?;
    }
    for old in ["misses.txt", "sites.txt", "card.ps2"] {
        let _ = fs::remove_file(dir.join(old));
    }
    let log = fs::File::create(dir.join("run.log"))?;
    let frames = options.frames.unwrap_or(3600);
    let mut c = Command::new(paths.work.join("native").join(exe("ps2run")));
    c.arg(paths.program()?).args(["--disc", disc, "--frames", &frames.to_string(), "--frame-every", "300"]);
    c.arg("--misses").arg(dir.join("misses.txt")).arg("--memcard").arg(dir.join("card.ps2")).arg("--frames-dir").arg(dir.join("shots"));
    c.args(["--press", "300:start"]);
    for (i, frame) in (360..frames).step_by(PRESS_EVERY).enumerate() {
        c.arg("--press").arg(format!("{frame}:{}", buttons[i % buttons.len()]));
    }
    c.env("PS2_VU_RECORD", dir.join("vu1")).env("PS2_VU0_RECORD", dir.join("vu0")).env("PS2_HW_SITES", dir.join("sites.txt"));
    let child = c.stdin(Stdio::null()).stdout(log.try_clone()?).stderr(log).spawn().context("cannot start the PC build")?;
    Ok(Run { name, dir, child })
}

/// Copies recordings that are not known yet; returns how many there were.
fn collect(from: &Path, to: &Path) -> Result<usize> {
    fs::create_dir_all(to)?;
    let mut new = 0;
    for entry in fs::read_dir(from)? {
        let entry = entry?;
        let target = to.join(entry.file_name());
        if !target.exists() {
            fs::copy(entry.path(), target)?;
            new += 1;
        }
    }
    Ok(new)
}

pub fn explore(paths: &Paths, options: &Options) -> Result<()> {
    println!("== exploring");
    let disc = disc(paths)?;
    vurecomp(paths)?;
    for round in 1..=options.rounds {
        build_pc(paths, options)?;
        let runs = ROUTES.iter().map(|(name, buttons)| start(paths, options, &disc, name, buttons)).collect::<Result<Vec<_>>>()?;
        let (mut misses, mut devices, mut programs) = (BTreeSet::new(), BTreeSet::new(), 0);
        for mut run in runs {
            let status = run.child.wait()?;
            let log = String::from_utf8_lossy(&fs::read(run.dir.join("run.log"))?).into_owned();
            let halted = log.lines().find_map(|l| l.strip_prefix("[ee] halted: ")).unwrap_or("ran to the end");
            println!("   round {round}, {}: {halted} ({status})", run.name);
            misses.extend(tokens(&run.dir.join("misses.txt")));
            devices.extend(tokens(&run.dir.join("sites.txt")));
            programs += collect(&run.dir.join("vu1"), &paths.game.join("vu1"))?;
            programs += collect(&run.dir.join("vu0"), &paths.game.join("vu0"))?;
        }
        let found = add_entries(&paths.game.join("entries.txt"), misses)?;
        // Code that meets a device where the translation expects memory leaves for the interpreter: right, only slower. So a new place
        // is worth another translation, but not another round of its own.
        let places = add_entries(&paths.game.join("sites.txt"), devices)?;
        println!("   round {round}: {found} new entry points, {programs} new vector programs, {places} new places that reach a device");
        if found > 0 || places > 0 {
            eerecomp(paths)?;
        }
        if programs > 0 {
            vurecomp(paths)?;
        }
        if found == 0 && programs == 0 {
            break;
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::token;

    #[test]
    fn entry_tokens_have_one_spelling() {
        assert_eq!(token("0010ABCD").as_deref(), Some("10abcd"));
        assert_eq!(token("0x10abcd").as_deref(), Some("10abcd"));
        assert_eq!(token("mod:0040").as_deref(), Some("mod:40"));
        assert_eq!(token("nonsense!"), None);
    }
}
