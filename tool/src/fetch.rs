//! Downloads with a pinned SHA-256: a file that does not match is never unpacked.
use anyhow::{bail, Context, Result};
use sha2::{Digest, Sha256};
use std::fs::{self, File};
use std::io::Read;
use std::path::Path;
use std::process::Command;

pub struct Package {
    pub name: &'static str,
    pub url: &'static str,
    pub sha256: &'static str,
}

pub const PS22SWITCH_URL: &str = "https://github.com/DevCrashDay/ps22switch.git";
pub const PS22SWITCH_COMMIT: &str = "f7b7c20483ada94bd8c04d3c471853e9f2730561";

pub const LLVM_MINGW: Package = Package {
    name: "llvm-mingw",
    url: "https://github.com/mstorsjo/llvm-mingw/releases/download/20260908/llvm-mingw-20260908-ucrt-x86_64.zip",
    sha256: "1bcf74d06b724aeecaa6412ca85f5b26fb1da770e7cdcefa9263c9c5c3ad34b6",
};
pub const LLVM_MINGW_DIR: &str = "llvm-mingw-20260908-ucrt-x86_64";

pub const SDL2_MINGW: Package = Package {
    name: "sdl2",
    url: "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.zip",
    sha256: "f15cff5fca62ec9381a016ef1d42a95c638cd72d2f226ba5781c76fe43dbd1ac",
};
pub const SDL2_MINGW_DIR: &str = "SDL2-2.32.10/x86_64-w64-mingw32";

/// The language of the mods' scripts; port/port.cmake names its folder.
pub const LUA: Package = Package {
    name: "lua",
    url: "https://www.lua.org/ftp/lua-5.4.8.tar.gz",
    sha256: "4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae",
};

macro_rules! wgpu {
    ($target:literal, $sha:literal) => {
        Package {
            name: "wgpu",
            url: concat!("https://github.com/gfx-rs/wgpu-native/releases/download/v29.0.1.1/wgpu-", $target, "-release.zip"),
            sha256: $sha,
        }
    };
}

pub fn wgpu() -> Result<Package> {
    Ok(match (std::env::consts::OS, std::env::consts::ARCH) {
        ("windows", "x86_64") => wgpu!("windows-x86_64-gnu", "d471e3614733c1d4ddd61bfd19868356477d0d37bf531bf8c6cb64a7f579bd2a"),
        ("linux", "x86_64") => wgpu!("linux-x86_64", "95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a"),
        ("linux", "aarch64") => wgpu!("linux-aarch64", "015fcdf1dbae82e614a783cc38017e5399ae0927a889fe9b69c9b664bc61b47a"),
        ("macos", "aarch64") => wgpu!("macos-aarch64", "a5797a37b1adf720bcd5dcffb291edbbd5b7b14be0a3874c28e6393a655a7a3e"),
        ("macos", "x86_64") => wgpu!("macos-x86_64", "8e2f7378548ddd0e2cf21e7d864dda46e953f0af724855a33778b85ead206d41"),
        (os, arch) => bail!("there is no wgpu-native build for {os} on {arch}"),
    })
}

fn sha256(path: &Path) -> Result<String> {
    let mut file = File::open(path)?;
    let mut hash = Sha256::new();
    let mut buffer = vec![0u8; 1 << 20];
    loop {
        let n = file.read(&mut buffer)?;
        if n == 0 {
            return Ok(hash.finalize().iter().map(|b| format!("{b:02x}")).collect());
        }
        hash.update(&buffer[..n]);
    }
}

/// Downloads `package` once and unpacks it into `<toolchain>/<name>`.
pub fn install(package: &Package, toolchain: &Path) -> Result<()> {
    let target = toolchain.join(package.name);
    let stamp = target.join(".sha256");
    if fs::read_to_string(&stamp).is_ok_and(|s| s.trim() == package.sha256) {
        return Ok(());
    }
    let downloads = toolchain.join("dl");
    fs::create_dir_all(&downloads)?;
    let zipped = package.url.ends_with(".zip");
    let archive = downloads.join(format!("{}.{}", package.name, if zipped { "zip" } else { "tar.gz" }));
    if !archive.is_file() || sha256(&archive)? != package.sha256 {
        println!("   downloading {}", package.name);
        let part = archive.with_extension("part");
        // curl comes with Windows 10 and later, macOS and practically every Linux
        let status = Command::new("curl").args(["-fsSL", "--retry", "3", "-o"]).arg(&part).arg(package.url).status().context("curl not found")?;
        if !status.success() {
            bail!("cannot download {} ({status})", package.url);
        }
        let got = sha256(&part)?;
        if got != package.sha256 {
            fs::remove_file(&part)?;
            bail!("{}: wrong SHA-256 {got}, expected {}", package.name, package.sha256);
        }
        fs::rename(&part, &archive)?;
    }
    println!("   unpacking {}", package.name);
    if zipped {
        zip::ZipArchive::new(File::open(&archive)?)?.extract(&target)?;
    } else {
        fs::create_dir_all(&target)?;
        // tar comes with the same systems as curl; a relative path, because some take the C: of a full one for a computer's name
        let from = Path::new("../dl").join(archive.file_name().context("no name")?);
        let status = Command::new("tar").arg("-xzf").arg(from).current_dir(&target).status().context("tar not found")?;
        if !status.success() {
            bail!("cannot unpack {} ({status})", archive.display());
        }
    }
    fs::write(stamp, package.sha256)?;
    Ok(())
}

pub fn copy_tree(from: &Path, to: &Path) -> Result<()> {
    fs::create_dir_all(to)?;
    for entry in fs::read_dir(from).with_context(|| format!("cannot read {}", from.display()))? {
        let entry = entry?;
        let target = to.join(entry.file_name());
        if entry.file_type()?.is_dir() {
            copy_tree(&entry.path(), &target)?;
        } else {
            fs::copy(entry.path(), &target)?;
        }
    }
    Ok(())
}
