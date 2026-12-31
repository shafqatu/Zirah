//! Zirah Remote's line: see src/remote/CONTRACT.md.
pub mod app;
pub mod check;
pub mod discover;
pub mod door;
pub mod fec;
pub mod keys;
pub mod knock;
pub mod media;
pub mod ossl;
pub mod proof;
pub mod rate;
pub mod relay;
pub mod seal;
pub mod tcp;
pub mod trips;
pub mod wipe;
pub mod wire;

/// Zirah Remote's own version of the line (both ends must have the same)
pub const PROTOCOL: u32 = 1;
/// The Zirah's UDP port, unless the shell says another
pub const PORT: u16 = 4741;
