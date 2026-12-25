//! B. Programs with raised rights: every setuid or setgid file in the tree,
//! as "mode owner group path", and every file with capabilities of its own
//! (security.capability, as ping may have), as "caps owner group path".
//! Owners are named from the image's own passwd and group (its /etc
//! defaults in usr/share/factory/etc), so a renumbered system account
//! doesn't show as a change; a number stays a number when it has no name.

use crate::report::Report;
use crate::walk::{shown, walk};
use std::collections::HashMap;
use std::ffi::{c_char, c_void, CString};
use std::fs;
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::MetadataExt;
use std::path::Path;

pub fn list(usr: &Path, r: &mut Report) -> Option<Vec<String>> {
    let users = names(&usr.join("share/factory/etc/passwd"));
    let groups = names(&usr.join("share/factory/etc/group"));
    let name = |map: &HashMap<u32, String>, id: u32| map.get(&id).cloned().unwrap_or_else(|| id.to_string());
    let mut lines = Vec::new();
    let found = walk(usr, &mut |rel, meta| {
        if !meta.is_file() {
            return;
        }
        let (owner, group) = (name(&users, meta.uid()), name(&groups, meta.gid()));
        if meta.mode() & 0o6000 != 0 {
            lines.push(format!("{:04o} {owner} {group} {}", meta.mode() & 0o7777, shown(rel)));
        }
        if let Some(caps) = capabilities(&usr.join(rel)) {
            lines.push(format!("{caps} {owner} {group} {}", shown(rel)));
        }
    });
    if let Err(e) = found {
        r.bad(format!("couldn't look through {} for setuid/setgid programs: {e}", usr.display()));
        return None;
    }
    lines.sort();
    let setid = lines.iter().filter(|l| !l.starts_with("cap")).count();
    r.ok(format!("{setid} setuid/setgid files and {} with file capabilities", lines.len() - setid));
    Some(lines)
}

/// id → name, from a passwd or group file
fn names(file: &Path) -> HashMap<u32, String> {
    let text = fs::read_to_string(file).unwrap_or_default();
    text.lines()
        .filter_map(|l| {
            let mut f = l.split(':');
            let name = f.next()?;
            let id = f.nth(1)?.parse().ok()?;
            Some((id, name.to_string()))
        })
        .collect()
}

extern "C" {
    // glibc's, which the standard library links anyway: a file's extended
    // attribute without following a symlink
    fn lgetxattr(path: *const c_char, name: *const c_char, value: *mut c_void, size: usize) -> isize;
}

const CAP_NAMES: [&str; 41] = [
    "chown", "dac_override", "dac_read_search", "fowner", "fsetid", "kill", "setgid", "setuid", "setpcap",
    "linux_immutable", "net_bind_service", "net_broadcast", "net_admin", "net_raw", "ipc_lock", "ipc_owner",
    "sys_module", "sys_rawio", "sys_chroot", "sys_ptrace", "sys_pacct", "sys_admin", "sys_boot", "sys_nice",
    "sys_resource", "sys_time", "sys_tty_config", "mknod", "lease", "audit_write", "audit_control", "setfcap",
    "mac_override", "mac_admin", "syslog", "wake_alarm", "block_suspend", "audit_read", "perfmon", "bpf",
    "checkpoint_restore",
];

/// A file's capabilities as getcap writes them ("cap_net_raw=ep"), or None.
fn capabilities(path: &Path) -> Option<String> {
    let c_path = CString::new(path.as_os_str().as_bytes()).ok()?;
    let mut buf = [0u8; 24];
    // SAFETY: both names are NUL-ended C strings and buf is as long as said
    let n = unsafe { lgetxattr(c_path.as_ptr(), c"security.capability".as_ptr(), buf.as_mut_ptr().cast(), buf.len()) };
    if n < 12 {
        return None;
    }
    // struct vfs_cap_data: magic and flags, then permitted and inheritable
    // as two 32-bit halves each (one half in revision 1)
    let word = |i: usize| u32::from_le_bytes(buf[i * 4..i * 4 + 4].try_into().unwrap());
    let magic = word(0);
    let effective = magic & 1 != 0;
    let (mut permitted, mut inheritable) = (word(1) as u64, word(2) as u64);
    if magic & 0xff00_0000 >= 0x0200_0000 && n >= 20 {
        permitted |= (word(3) as u64) << 32;
        inheritable |= (word(4) as u64) << 32;
    }
    // capabilities grouped by their letters, as getcap does
    let mut groups: Vec<(String, Vec<String>)> = Vec::new();
    for bit in 0..64 {
        let (p, i) = (permitted >> bit & 1 == 1, inheritable >> bit & 1 == 1);
        if !p && !i {
            continue;
        }
        let letters = format!("{}{}{}", if effective && p { "e" } else { "" }, if i { "i" } else { "" }, if p { "p" } else { "" });
        let cap = CAP_NAMES.get(bit).map_or_else(|| format!("cap_{bit}"), |n| format!("cap_{n}"));
        match groups.iter_mut().find(|(l, _)| *l == letters) {
            Some((_, caps)) => caps.push(cap),
            None => groups.push((letters, vec![cap])),
        }
    }
    if groups.is_empty() {
        return None;
    }
    let mut text: Vec<String> = groups.into_iter().map(|(l, caps)| format!("{}={l}", caps.join(","))).collect();
    // revision 3 names the user namespace's root it applies to
    if magic & 0xff00_0000 == 0x0300_0000 && n >= 24 && word(5) != 0 {
        text.push(format!("rootid={}", word(5)));
    }
    // one word, so each line keeps its four fields
    Some(text.join(";"))
}
