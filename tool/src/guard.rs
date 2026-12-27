//! Refuses game files, and anything made from them, in the repository.
use anyhow::{bail, Context, Result};
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;
use std::process::Command;

const EXTENSIONS: &[&str] = &[
    "iso", "chd", "cue", "bin", "img", "elf", "irx", "nro", "nso", "ps2", "dff", "txd", "col", "ifp", "ipl", "ide", "scm", "gxt", "pss",
    "vb", "dir", "raw", "sdt",
];
const MAX_SIZE: u64 = 1 << 20;

fn reason(path: &Path) -> Result<Option<String>> {
    let extension = path.extension().and_then(|e| e.to_str()).unwrap_or_default().to_ascii_lowercase();
    if EXTENSIONS.contains(&extension.as_str()) {
        return Ok(Some(format!(".{extension} files are game data or built from it")));
    }
    let mut file = File::open(path)?;
    let size = file.metadata()?.len();
    if size > MAX_SIZE {
        return Ok(Some(format!("{size} bytes is more than any source file here needs")));
    }
    let mut head = [0u8; 256];
    let n = file.read(&mut head)?;
    if head[..n].starts_with(b"\x7fELF") {
        return Ok(Some("it is an ELF executable".into()));
    }
    // what eerecomp and vurecomp write
    if ["unit_", "vu1_", "vu0_", "vu1x_"].iter().any(|p| path.file_name().is_some_and(|f| f.to_string_lossy().starts_with(p)))
        && extension == "cpp"
    {
        return Ok(Some("it is C++ translated from the game".into()));
    }
    if size > 17 * 2048 {
        file.seek(SeekFrom::Start(16 * 2048 + 1))?;
        let mut id = [0u8; 5];
        file.read_exact(&mut id)?;
        if &id == b"CD001" {
            return Ok(Some("it is a disc image".into()));
        }
    }
    Ok(None)
}

/// Checks every tracked, staged and untracked (not ignored) file.
pub fn check(root: &Path) -> Result<()> {
    let out = Command::new("git")
        .args(["ls-files", "-z", "--cached", "--others", "--exclude-standard"])
        .current_dir(root)
        .output()
        .context("cannot run git")?;
    if !out.status.success() {
        bail!("git ls-files failed: {}", String::from_utf8_lossy(&out.stderr));
    }
    let mut count = 0;
    let mut bad = Vec::new();
    for name in String::from_utf8_lossy(&out.stdout).split('\0').filter(|n| !n.is_empty()) {
        let path = root.join(name);
        if !path.is_file() {
            continue; // deleted in the working tree
        }
        count += 1;
        if let Some(why) = reason(&path)? {
            bad.push(format!("  {name}: {why}"));
        }
    }
    if !bad.is_empty() {
        bail!("these files must not be in the repository:\n{}", bad.join("\n"));
    }
    println!("guard: {count} files checked, no game files");
    Ok(())
}
