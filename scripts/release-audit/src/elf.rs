//! Just enough of ELF to see how a program or library was built: 64-bit
//! little-endian files (aarch64 and x86-64), read from their program headers,
//! dynamic section, dynamic symbols and GNU property note.

use std::fs::File;
use std::io::{self, Read};
use std::os::unix::fs::FileExt;
use std::path::Path;

pub const ET_EXEC: u16 = 2;
pub const ET_DYN: u16 = 3;
pub const EM_X86_64: u16 = 62;
pub const EM_AARCH64: u16 = 183;

pub const PT_LOAD: u32 = 1;
pub const PT_DYNAMIC: u32 = 2;
pub const PT_INTERP: u32 = 3;
const PT_NOTE: u32 = 4;
pub const PT_GNU_STACK: u32 = 0x6474_e551;
pub const PT_GNU_RELRO: u32 = 0x6474_e552;
const PT_GNU_PROPERTY: u32 = 0x6474_e553;
pub const PF_X: u32 = 1;
pub const PF_W: u32 = 2;

pub const DT_RPATH: i64 = 15;
pub const DT_TEXTREL: i64 = 22;
pub const DT_BIND_NOW: i64 = 24;
pub const DT_RUNPATH: i64 = 29;
pub const DT_FLAGS: i64 = 30;
pub const DT_FLAGS_1: i64 = 0x6fff_fffb;
const DT_STRTAB: i64 = 5;
const DT_STRSZ: i64 = 10;
pub const DF_TEXTREL: u64 = 0x4;
pub const DF_BIND_NOW: u64 = 0x8;
pub const DF_1_NOW: u64 = 0x1;
pub const DF_1_PIE: u64 = 0x0800_0000;

const SHT_DYNSYM: u32 = 11;
const NT_GNU_PROPERTY_TYPE_0: u32 = 5;
const GNU_PROPERTY_AARCH64_FEATURE_1_AND: u32 = 0xc000_0000;
const GNU_PROPERTY_X86_FEATURE_1_AND: u32 = 0xc000_0002;

/// Nothing an ELF file of ours holds in one piece is bigger than this; a
/// header that says otherwise is broken.
const MOST: u64 = 512 << 20;

pub struct Segment {
    pub kind: u32,
    pub flags: u32,
    offset: u64,
    vaddr: u64,
    filesz: u64,
    align: u64,
}

struct Section {
    kind: u32,
    offset: u64,
    size: u64,
    link: u32,
    entsize: u64,
}

pub struct Elf {
    file: File,
    len: u64,
    pub kind: u16,
    pub machine: u16,
    pub segments: Vec<Segment>,
    sections: Vec<Section>,
}

/// What a file turned out to be.
pub enum Opened {
    Elf(Elf),
    NotElf,
    /// ELF, but not 64-bit little-endian: not read
    OtherElf,
}

fn u16_at(b: &[u8], at: usize) -> u16 {
    u16::from_le_bytes([b[at], b[at + 1]])
}
fn u32_at(b: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(b[at..at + 4].try_into().unwrap())
}
fn u64_at(b: &[u8], at: usize) -> u64 {
    u64::from_le_bytes(b[at..at + 8].try_into().unwrap())
}
fn broken(what: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, what.to_string())
}
fn align_up(n: usize, align: usize) -> usize {
    n.div_ceil(align) * align
}

/// Does the file start with ELF's magic?
pub fn is_elf(path: &Path) -> bool {
    let mut magic = [0u8; 4];
    File::open(path).and_then(|mut f| f.read_exact(&mut magic)).is_ok() && magic == *b"\x7fELF"
}

impl Elf {
    pub fn open(path: &Path) -> io::Result<Opened> {
        let file = File::open(path)?;
        let len = file.metadata()?.len();
        let mut head = [0u8; 64];
        if len < 64 || file.read_exact_at(&mut head, 0).is_err() {
            return Ok(Opened::NotElf);
        }
        if head[..4] != *b"\x7fELF" {
            return Ok(Opened::NotElf);
        }
        // EI_CLASS 2 = 64-bit, EI_DATA 1 = little-endian
        if head[4] != 2 || head[5] != 1 {
            return Ok(Opened::OtherElf);
        }
        let mut elf = Elf {
            file,
            len,
            kind: u16_at(&head, 16),
            machine: u16_at(&head, 18),
            segments: Vec::new(),
            sections: Vec::new(),
        };
        let (phoff, phentsize, phnum) = (u64_at(&head, 32), u16_at(&head, 54) as u64, u16_at(&head, 56) as u64);
        let (shoff, shentsize, shnum) = (u64_at(&head, 40), u16_at(&head, 58) as u64, u16_at(&head, 60) as u64);
        if phnum > 0 {
            if phentsize < 56 {
                return Err(broken("program header entries too small"));
            }
            let table = elf.read(phoff, phentsize * phnum)?;
            for i in 0..phnum as usize {
                let p = &table[i * phentsize as usize..];
                elf.segments.push(Segment {
                    kind: u32_at(p, 0),
                    flags: u32_at(p, 4),
                    offset: u64_at(p, 8),
                    vaddr: u64_at(p, 16),
                    filesz: u64_at(p, 32),
                    align: u64_at(p, 48),
                });
            }
        }
        // Section headers only for the dynamic symbols; stripping keeps them
        if shoff != 0 && shnum > 0 && shentsize >= 64 {
            let table = elf.read(shoff, shentsize * shnum)?;
            for i in 0..shnum as usize {
                let s = &table[i * shentsize as usize..];
                elf.sections.push(Section {
                    kind: u32_at(s, 4),
                    offset: u64_at(s, 24),
                    size: u64_at(s, 32),
                    link: u32_at(s, 40),
                    entsize: u64_at(s, 56),
                });
            }
        }
        Ok(Opened::Elf(elf))
    }

    /// `len` bytes from `offset`, all inside the file.
    fn read(&self, offset: u64, len: u64) -> io::Result<Vec<u8>> {
        let end = offset.checked_add(len).ok_or_else(|| broken("offset past the end"))?;
        if end > self.len || len > MOST {
            return Err(broken("a part reaches past the end of the file"));
        }
        let mut buf = vec![0u8; len as usize];
        self.file.read_exact_at(&mut buf, offset)?;
        Ok(buf)
    }

    pub fn has(&self, kind: u32) -> bool {
        self.segments.iter().any(|s| s.kind == kind)
    }

    pub fn segment(&self, kind: u32) -> Option<&Segment> {
        self.segments.iter().find(|s| s.kind == kind)
    }

    /// The file offset of a virtual address, through the PT_LOAD segments.
    fn offset_of(&self, addr: u64) -> Option<u64> {
        self.segments
            .iter()
            .find(|s| s.kind == PT_LOAD && addr >= s.vaddr && addr - s.vaddr < s.filesz)
            .map(|s| s.offset + (addr - s.vaddr))
    }

    /// The dynamic section's (tag, value) entries, up to DT_NULL; none for a
    /// program without one (a static, non-PIE one).
    pub fn dynamic(&self) -> io::Result<Vec<(i64, u64)>> {
        let Some(seg) = self.segment(PT_DYNAMIC) else { return Ok(Vec::new()) };
        let data = self.read(seg.offset, seg.filesz)?;
        let mut entries = Vec::new();
        for e in data.chunks_exact(16) {
            let tag = u64_at(e, 0) as i64;
            if tag == 0 {
                break;
            }
            entries.push((tag, u64_at(e, 8)));
        }
        Ok(entries)
    }

    /// The strings that DT_RPATH and DT_RUNPATH entries point into.
    pub fn dynamic_strings(&self, dynamic: &[(i64, u64)]) -> io::Result<Vec<u8>> {
        let find = |tag| dynamic.iter().find(|(t, _)| *t == tag).map(|(_, v)| *v);
        let (Some(addr), Some(size)) = (find(DT_STRTAB), find(DT_STRSZ)) else { return Ok(Vec::new()) };
        let offset = self.offset_of(addr).ok_or_else(|| broken("DT_STRTAB isn't in a loaded segment"))?;
        self.read(offset, size)
    }

    /// The names in the dynamic symbol table (what the program takes from
    /// its libraries and what it offers), or None when it has none.
    pub fn dynamic_symbols(&self) -> io::Result<Option<Vec<String>>> {
        let Some(syms) = self.sections.iter().find(|s| s.kind == SHT_DYNSYM) else { return Ok(None) };
        let strs = self.sections.get(syms.link as usize).ok_or_else(|| broken(".dynsym's string table is missing"))?;
        let entsize = if syms.entsize >= 24 { syms.entsize as usize } else { 24 };
        let table = self.read(syms.offset, syms.size)?;
        let names = self.read(strs.offset, strs.size)?;
        let mut out = Vec::new();
        for sym in table.chunks_exact(entsize).skip(1) {
            let name = string_at(&names, u32_at(sym, 0) as u64);
            if !name.is_empty() {
                out.push(name);
            }
        }
        Ok(Some(out))
    }

    /// The processor's control-flow marks from the GNU property note: on
    /// aarch64 bit 0 = BTI, bit 1 = PAC; on x86-64 bit 0 = IBT, bit 1 =
    /// SHSTK. The linker sets one only when every object it linked had it.
    pub fn feature_bits(&self) -> io::Result<u32> {
        let wanted = match self.machine {
            EM_AARCH64 => GNU_PROPERTY_AARCH64_FEATURE_1_AND,
            EM_X86_64 => GNU_PROPERTY_X86_FEATURE_1_AND,
            _ => return Ok(0),
        };
        let mut notes: Vec<&Segment> = self.segments.iter().filter(|s| s.kind == PT_GNU_PROPERTY).collect();
        if notes.is_empty() {
            notes = self.segments.iter().filter(|s| s.kind == PT_NOTE).collect();
        }
        for seg in notes {
            let data = self.read(seg.offset, seg.filesz)?;
            let align = if seg.align >= 8 { 8 } else { 4 };
            let mut at = 0;
            while at + 12 <= data.len() {
                let (namesz, descsz, kind) = (u32_at(&data, at) as usize, u32_at(&data, at + 4) as usize, u32_at(&data, at + 8));
                let desc_at = align_up(at + 12 + namesz, align);
                let next = align_up(desc_at + descsz, align);
                if desc_at + descsz > data.len() {
                    break;
                }
                if kind == NT_GNU_PROPERTY_TYPE_0 && data[at + 12..at + 12 + namesz] == *b"GNU\0" {
                    let desc = &data[desc_at..desc_at + descsz];
                    let mut p = 0;
                    while p + 8 <= desc.len() {
                        let (pkind, size) = (u32_at(desc, p), u32_at(desc, p + 4) as usize);
                        if p + 8 + size > desc.len() {
                            break;
                        }
                        if pkind == wanted && size >= 4 {
                            return Ok(u32_at(desc, p + 8));
                        }
                        // each property's data is padded to 8 bytes in 64-bit files
                        p = align_up(p + 8 + size, 8);
                    }
                }
                at = next;
            }
        }
        Ok(0)
    }
}

/// The NUL-ended string at `offset` in a string table.
pub fn string_at(table: &[u8], offset: u64) -> String {
    let Some(rest) = table.get(offset as usize..) else { return String::new() };
    let end = rest.iter().position(|&b| b == 0).unwrap_or(rest.len());
    String::from_utf8_lossy(&rest[..end]).into_owned()
}
