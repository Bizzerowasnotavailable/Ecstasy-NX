//! Profile-guided build: an `.nro` built with `--record` counts what the game runs while it is played, and the next build lets the compiler
//! use those counts. The counts are made from the game, so they stay in the ignored `work` folder like everything else.
use anyhow::{bail, Context, Result};
use sha2::{Digest, Sha256};
use std::fs;
use std::path::{Path, PathBuf};

/// The name GCC looks for: the object's path inside the build folder, with `#` for every separator.
fn stored_name(recorded: &str) -> Option<String> {
    let inside = &recorded[recorded.find("CMakeFiles")?..];
    Some(inside.replace(['/', '\\'], "#"))
}

/// The folder of the profile that `import` stored last, if there is one.
pub fn stored(work: &Path) -> Option<PathBuf> {
    fs::read_dir(work.join("profile")).ok()?.filter_map(|e| Some(e.ok()?.path())).find(|p| p.is_dir())
}

/// Takes the `pgo` folder the recording `.nro` wrote on the SD card. The profile gets a folder named after its contents: a new one changes
/// the compiler's options, so ninja builds everything again.
pub fn import(work: &Path, from: &Path) -> Result<()> {
    let index = fs::read_to_string(from.join("index.txt"))
        .with_context(|| format!("{} holds no index.txt: give the folder switch/ecstasy/pgo of the SD card", from.display()))?;
    let (mut files, mut hash) = (Vec::new(), Sha256::new());
    for line in index.lines() {
        let Some((number, path)) = line.split_once(' ') else { continue };
        let Some(name) = stored_name(path.trim()) else { bail!("not a path of this build: {path}") };
        let Ok(data) = fs::read(from.join(format!("{number}.gcda"))) else { continue };
        hash.update(&name);
        hash.update(&data);
        files.push((name, data));
    }
    if files.is_empty() {
        bail!("no recorded files in {}: play for at least three minutes, or leave the game with its own exit", from.display());
    }
    let folder = work.join("profile");
    if folder.exists() {
        fs::remove_dir_all(&folder)?;
    }
    let folder = folder.join(hash.finalize().iter().take(6).map(|b| format!("{b:02x}")).collect::<String>());
    fs::create_dir_all(&folder)?;
    for (name, data) in &files {
        fs::write(folder.join(name), data)?;
    }
    println!("   {} recorded files stored; `ecstasy nro` uses them from now on", files.len());
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::stored_name;

    #[test]
    fn names_are_what_gcc_looks_for() {
        let want = Some("CMakeFiles#ps2game.dir#C_#x#unit.cpp.gcda".to_string());
        assert_eq!(stored_name("C:\\a\\switch-pgo\\CMakeFiles/ps2game.dir/C_/x/unit.cpp.gcda"), want);
        assert_eq!(stored_name("/home/a/work/switch-pgo/CMakeFiles/ps2game.dir/C_/x/unit.cpp.gcda"), want);
        assert_eq!(stored_name("/tmp/other.gcda"), None);
    }
}
