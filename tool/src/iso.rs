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

    /// Reads a file by its path on the disc; names compare without case and without the `;1` version.
    pub fn read(&mut self, path: &str) -> Result<Vec<u8>> {
        let (mut lba, mut size) = self.root;
        let mut parts = path.split(['/', '\\']).filter(|p| !p.is_empty()).peekable();
        while let Some(part) = parts.next() {
            let dir = self.sectors(lba, size)?;
            let (found, is_dir) = find(&dir, part).with_context(|| format!("{path} is not on the disc"))?;
            if parts.peek().is_some() != is_dir {
                bail!("{path} is not a file on the disc");
            }
            (lba, size) = found;
        }
        self.sectors(lba, size)
    }
}

fn extent(record: &[u8]) -> (u32, u32) {
    let u32_at = |o: usize| u32::from_le_bytes([record[o], record[o + 1], record[o + 2], record[o + 3]]);
    (u32_at(2), u32_at(10))
}

fn find(dir: &[u8], name: &str) -> Option<((u32, u32), bool)> {
    let mut at = 0usize;
    while at < dir.len() {
        let len = dir[at] as usize;
        if len == 0 {
            // records do not cross sectors: the rest of this one is padding
            at = (at / SECTOR as usize + 1) * SECTOR as usize;
            continue;
        }
        let record = dir.get(at..at + len)?;
        let id = record.get(33..33 + record[32] as usize)?;
        let id = String::from_utf8_lossy(id);
        let plain = id.split(';').next().unwrap_or_default();
        if plain.eq_ignore_ascii_case(name) {
            return Some((extent(record), record[25] & 2 != 0));
        }
        at += len;
    }
    None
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
