//! Every entry under a folder, without following symlinks (a link to / in the
//! image must not take the walk out of it).

use std::fs::{self, Metadata};
use std::io;
use std::path::{Path, PathBuf};

/// Calls `f` with each entry's path below `top` (relative, "bin/sudo") and
/// its own metadata (a symlink's, not its target's). Sorted by name, so the
/// order is the same each time.
pub fn walk(top: &Path, f: &mut dyn FnMut(&Path, &Metadata)) -> io::Result<()> {
    let mut folders = vec![PathBuf::new()];
    while let Some(rel) = folders.pop() {
        let mut entries: Vec<_> = fs::read_dir(top.join(&rel))
            .map_err(|e| io::Error::new(e.kind(), format!("{}: {e}", top.join(&rel).display())))?
            .collect::<io::Result<_>>()?;
        entries.sort_by_key(|e| e.file_name());
        let mut inner = Vec::new();
        for entry in &entries {
            let path = rel.join(entry.file_name());
            let meta = entry.metadata()?;
            f(&path, &meta);
            if meta.is_dir() {
                inner.push(path);
            }
        }
        // backwards onto the stack, so the folders come out in name order
        folders.extend(inner.into_iter().rev());
    }
    Ok(())
}

/// How a path in the tree reads on the running system: "/usr/bin/sudo".
pub fn shown(rel: &Path) -> String {
    format!("/usr/{}", rel.display())
}
