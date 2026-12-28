//! Just enough ISO 9660 to find and read files on a PS2 disc image.
use anyhow::{bail, Context, Result};
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;

const SECTOR: u64 = 2048;

pub struct Iso {
    file: File,
    root: (u32, u32),
}

impl Iso {
    pub fn open(path: &Path) -> Result<Self> {
        let mut file = File::open(path).with_context(|| format!("cannot open {}", path.display()))?;
        let mut pvd = [0u8; SECTOR as usize];
        file.seek(SeekFrom::Start(16 * SECTOR))?;
        file.read_exact(&mut pvd).context("the file is too short to be a disc image")?;
        if &pvd[1..6] != b"CD001" {
            bail!("{} is not an ISO 9660 disc image", path.display());
        }
        let root = extent(&pvd[156..190]);
        Ok(Self { file, root })
    }

    fn sectors(&mut self, lba: u32, size: u32) -> Result<Vec<u8>> {
        let mut data = vec![0u8; size as usize];
        self.file.seek(SeekFrom::Start(u64::from(lba) * SECTOR))?;
        self.file.read_exact(&mut data).context("the disc image ends early")?;
        Ok(data)
    }

    /// Finds a file or folder by its path on the disc; names compare without case and without the `;1` version.
    fn find(&mut self, path: &str) -> Result<Record> {
        let mut at = Record { name: String::new(), lba: self.root.0, size: self.root.1, folder: true };
        for part in path.split(['/', '\\']).filter(|p| !p.is_empty()) {
            let inside = if at.folder { records(&self.sectors(at.lba, at.size)?) } else { Vec::new() };
            at = inside.into_iter().find(|r| r.name.eq_ignore_ascii_case(part)).with_context(|| format!("{path} is not on the disc"))?;
        }
        Ok(at)
    }

    pub fn read(&mut self, path: &str) -> Result<Vec<u8>> {
        let at = self.find(path)?;
        if at.folder {
            bail!("{path} is not a file on the disc");
        }
        self.sectors(at.lba, at.size)
    }

    /// The names in a folder, or nothing for a file.
    pub fn list(&mut self, path: &str) -> Result<Option<Vec<String>>> {
        let at = self.find(path)?;
        if !at.folder {
            return Ok(None);
        }
        let inside = records(&self.sectors(at.lba, at.size)?);
        Ok(Some(inside.into_iter().map(|r| r.name + if r.folder { "/" } else { "" }).collect()))
    }
}

fn extent(record: &[u8]) -> (u32, u32) {
    let u32_at = |o: usize| u32::from_le_bytes([record[o], record[o + 1], record[o + 2], record[o + 3]]);
    (u32_at(2), u32_at(10))
}

struct Record {
    name: String,
    lba: u32,
    size: u32,
    folder: bool,
}

fn records(dir: &[u8]) -> Vec<Record> {
    let mut found = Vec::new();
    let mut at = 0usize;
    while at < dir.len() {
        let len = dir[at] as usize;
        if len == 0 {
            // records do not cross sectors: the rest of this one is padding
            at = (at / SECTOR as usize + 1) * SECTOR as usize;
            continue;
        }
        let Some(record) = dir.get(at..at + len).filter(|r| len > 33 && r.len() >= 33 + r[32] as usize) else { break };
        let id = String::from_utf8_lossy(&record[33..33 + record[32] as usize]).into_owned();
        // the folder itself and the one above it are called 0 and 1
        if id != "\0" && id != "\u{1}" {
            let (lba, size) = extent(record);
            found.push(Record { name: id.split(';').next().unwrap_or_default().into(), lba, size, folder: record[25] & 2 != 0 });
        }
        at += len;
    }
    found
}

/// The program SYSTEM.CNF boots: `BOOT2 = cdrom0:\SLUS_123.45;1` gives `SLUS_123.45`.
pub fn boot_program(system_cnf: &str) -> Result<String> {
    for line in system_cnf.lines() {
        let Some((key, value)) = line.split_once('=') else { continue };
        if !key.trim().eq_ignore_ascii_case("BOOT2") {
            continue;
        }
        let value = value.trim();
        let value = value.rsplit([':', '\\', '/']).next().unwrap_or_default();
        let name = value.split(';').next().unwrap_or_default();
        if !name.is_empty() && name.chars().all(|c| c.is_ascii_alphanumeric() || "._-".contains(c)) {
            return Ok(name.to_string());
        }
    }
    bail!("SYSTEM.CNF names no BOOT2 program: is this a PlayStation 2 disc?")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_boot_line() {
        assert_eq!(boot_program("BOOT2 = cdrom0:\\ABCD_123.45;1\r\nVER = 1.00\r\n").unwrap(), "ABCD_123.45");
        assert!(boot_program("BOOT = cdrom:\\ABCD_123.45;1").is_err());
        assert!(boot_program("BOOT2 = cdrom0:\\*;1").is_err());
    }
}
