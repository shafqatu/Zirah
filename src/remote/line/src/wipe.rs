//! Wiping secrets (come-back keys, and copies of them) before their memory is
//! let go: volatile writes, so the compiler can't drop them as dead stores
//! before the memory is freed
use std::sync::atomic::{compiler_fence, Ordering};

pub fn bytes(b: &mut [u8]) {
    for x in b.iter_mut() {
        // SAFETY: x is a valid, aligned, exclusive reference to one byte
        unsafe { std::ptr::write_volatile(x, 0) };
    }
    compiler_fence(Ordering::SeqCst);
}

/// Wipes the text and leaves it empty (its own buffer, not a copy)
pub fn string(s: &mut String) {
    let mut v = std::mem::take(s).into_bytes();
    bytes(&mut v);
}

/// Text that's wiped when it goes (a come-back key in hex)
pub struct Secret(pub String);

impl Drop for Secret {
    fn drop(&mut self) {
        string(&mut self.0);
    }
}

impl std::fmt::Debug for Secret {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("Secret(…)")
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn wiped_and_empty() {
        let mut b = vec![7u8; 40];
        super::bytes(&mut b);
        assert!(b.iter().all(|&x| x == 0));
        let mut s = String::from("00ff");
        super::string(&mut s);
        assert!(s.is_empty());
    }
}
