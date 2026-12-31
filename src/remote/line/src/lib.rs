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
pub mod seal;
pub mod trips;
pub mod wire;

/// Zirah Remote's own version of the line (both ends must have the same)
pub const PROTOCOL: u32 = 1;
/// What this Zirah does beyond what version 1 began with, said in HELLO_BACK
/// ("offers"): an app uses each only if it's offered, so an older Zirah and
/// an older app (remote-v0.1.0) go on as before. "view": the app may tell its
/// window's size and scale (VIEW, CONTRACT.md "The app's window"). "screens":
/// it hears of the Zirah's screens (SCREENS) and may show another, or more at
/// once in more windows (SHOW, CONTRACT.md "Several screens")
pub const OFFERS: &[&str] = &["view", "screens"];
/// The Zirah's UDP port, unless the shell says another
pub const PORT: u16 = 4741;
