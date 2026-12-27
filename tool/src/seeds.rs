//! Entry points in start-up tables that eerecomp does not recognise.
//!
//! Some compilers emit one helper, `run(first, last)`, that calls every pointer of a table, and pass the table's bounds in $a0 and $a1.
//! The code those pointers lead to is reached no other way, so without this every constructor costs one exploring round.
use anyhow::{bail, Context, Result};
use std::collections::BTreeSet;

const JR_RA: u32 = 0x03E0_0008;
const A0: u32 = 4;
const A1: u32 = 5;

struct Image {
    base: u32,
    words: Vec<u32>,
}

impl Image {
    fn load(elf: &[u8]) -> Result<Self> {
        let u32_at = |o: usize| elf.get(o..o + 4).map(|b| u32::from_le_bytes([b[0], b[1], b[2], b[3]])).context("the ELF is cut short");
        let u16_at = |o: usize| elf.get(o..o + 2).map(|b| u16::from_le_bytes([b[0], b[1]])).context("the ELF is cut short");
        if !elf.starts_with(b"\x7fELF\x01\x01") {
            bail!("the boot program is not a 32-bit little-endian ELF");
        }
        let (table, size, count) = (u32_at(28)? as usize, u16_at(42)? as usize, u16_at(44)? as usize);
        for i in 0..count {
            let header = table + i * size;
            let (kind, offset, base, bytes) = (u32_at(header)?, u32_at(header + 4)?, u32_at(header + 8)?, u32_at(header + 16)?);
            if kind == 1 && bytes > 0 {
                let words = (0..bytes as usize / 4).map(|w| u32_at(offset as usize + w * 4)).collect::<Result<_>>()?;
                return Ok(Self { base, words });
            }
        }
        bail!("the boot program has no loadable segment")
    }

    fn at(&self, address: u32) -> Option<u32> {
        let offset = address.checked_sub(self.base)?;
        (offset % 4 == 0).then(|| self.words.get(offset as usize / 4).copied()).flatten()
    }

    fn address(&self, index: usize) -> u32 {
        self.base + index as u32 * 4
    }

    /// Helpers that load a pointer, call it and step to the next word: `lw $v0, 0($s)`, `jalr $v0`, `addiu $x, $s, 4`.
    fn table_runners(&self) -> BTreeSet<u32> {
        let mut found = BTreeSet::new();
        for i in 0..self.words.len().saturating_sub(4) {
            let [load, call, _, step] = [self.words[i], self.words[i + 1], self.words[i + 2], self.words[i + 3]];
            let (pointer, target) = (load >> 21 & 31, load >> 16 & 31);
            let is_load = load >> 26 == 35 && load & 0xFFFF == 0;
            let is_call = call & 0xFC1F_FFFF == 0x0000_F809 && call >> 21 & 31 == target;
            let is_step = step >> 26 == 9 && step >> 21 & 31 == pointer && step & 0xFFFF == 4;
            if !(is_load && is_call && is_step) {
                continue;
            }
            // back to the start of the function: the word behind the previous return's delay slot, past the padding
            if let Some(end) = (i.saturating_sub(32)..i).rev().find(|&k| self.words[k] == JR_RA) {
                if let Some(start) = (end + 2..i).find(|&k| self.words[k] != 0) {
                    found.insert(self.address(start));
                }
            }
        }
        found
    }

    /// The constant `register` holds at a call, from the `lui`/`addiu` or `lui`/`ori` around it (the delay slot counts).
    fn constant(&self, call: usize, register: u32) -> Option<u32> {
        let (mut high, mut value) = ([None::<u32>; 32], None);
        for i in call.saturating_sub(16)..=call + 1 {
            let word = *self.words.get(i)?;
            let (op, rs, rt, imm) = (word >> 26, (word >> 21 & 31) as usize, (word >> 16 & 31) as usize, word & 0xFFFF);
            let result = match op {
                15 => Some(imm << 16),
                9 => high[rs].map(|h| h.wrapping_add(imm as u16 as i16 as u32)),
                13 => high[rs].map(|h| h | imm),
                _ => continue,
            };
            high[rt] = result;
            if rt as u32 == register {
                value = result;
            }
        }
        value
    }
}

/// Every function pointer in a table that a start-up helper of this program walks.
pub fn start_up_tables(elf: &[u8]) -> Result<BTreeSet<u32>> {
    let image = Image::load(elf)?;
    let runners = image.table_runners();
    let mut seeds = BTreeSet::new();
    for (i, word) in image.words.iter().enumerate() {
        let target = (word & 0x03FF_FFFF) << 2 | image.address(i) & 0xF000_0000;
        // j as well as jal: the call is often the last thing its function does
        if !matches!(word >> 26, 2 | 3) || !runners.contains(&target) {
            continue;
        }
        let (Some(first), Some(last)) = (image.constant(i, A0), image.constant(i, A1)) else { continue };
        if first >= last || last - first > 0x4000 {
            continue;
        }
        let table: Option<Vec<u32>> = (first..last).step_by(4).map(|a| image.at(a)).collect();
        // all of it has to point into the program, or it is not a table of functions
        if let Some(table) = table.filter(|t| t.iter().all(|&p| image.at(p).is_some_and(|w| w != 0))) {
            println!("   start-up table {first:#x}..{last:#x}: {} functions", table.len());
            seeds.extend(table);
        }
    }
    Ok(seeds)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn finds_a_table_passed_by_its_bounds() {
        for call in [0x0C04_0004, 0x0804_0004] {
            assert_eq!(start_up_tables(&program(call)).unwrap().into_iter().collect::<Vec<_>>(), [0x0010_00A0, 0x0010_00B0]);
        }
    }

    /// A made-up program: a table runner at 0x100010, a caller (`jal` or `j`), two constructors.
    fn program(call: u32) -> Vec<u8> {
        let mut words = vec![0u32; 64];
        words[0] = JR_RA;
        words[4] = 0x27BD_FFD0; // runner at 0x100010
        words[8] = 0x8E02_0000;
        words[9] = 0x0040_F809;
        words[11] = 0x2610_0004;
        words[16] = 0x3C04_0010; // lui $a0, 0x10
        words[17] = 0x3C05_0010; // lui $a1, 0x10
        words[18] = 0x2484_00C0; // addiu $a0, $a0, 0xC0
        words[19] = call;
        words[20] = 0x24A5_00C8; // addiu $a1, $a1, 0xC8 (delay slot)
        words[40] = JR_RA;
        words[44] = JR_RA;
        words[48] = 0x0010_00A0;
        words[49] = 0x0010_00B0;
        let mut elf = vec![0u8; 84];
        elf[..6].copy_from_slice(b"\x7fELF\x01\x01");
        elf[28] = 52;
        elf[42] = 32;
        elf[44] = 1;
        for (offset, value) in [(52, 1u32), (56, 84), (60, 0x0010_0000), (68, 256)] {
            elf[offset..offset + 4].copy_from_slice(&value.to_le_bytes());
        }
        elf.extend(words.iter().flat_map(|w| w.to_le_bytes()));
        elf
    }
}
