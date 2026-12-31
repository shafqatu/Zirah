//! Sound and the microphone (CONTRACT.md "Sound and the microphone"): Opus
//! packets of 20 ms as QUIC datagrams, sealed like everything else, never
//! waited for. desk.rs's "sound" (the Zirah's sound plays on the app's
//! computer) and "mic" (the app computer's microphone on the Zirah, only once
//! the person asked, each time, and the Zirah said so).
//!
//! A datagram: 8 bytes of header, then Opus.
//!   0  kind     SOUND (the Zirah → the app) or MIC (the app → the Zirah)
//!   1  flags    bit 0: the packet before this one is here too, after it
//!   2  length   u16: this packet's Opus
//!   4  number   u32, counting up from 1, one a packet
//!   8  this packet (length bytes), then the one before (the rest), if bit 0
//!
//! The packet before goes again on a line that loses some (1 in 100 or more),
//! so one lost datagram costs nothing; Opus' own spares can't be used, as a
//! web page's decoder doesn't take them.
//!
//! The kinds are numbers no picture datagram has (fec.rs's are 1 and 2), and
//! an app is sent them only once it said "sound" in its HELLO.
use bytes::{BufMut, Bytes, BytesMut};
use std::collections::VecDeque;

pub const SOUND: u8 = 0x75;
pub const MIC: u8 = 0x76;
pub const HEADER: usize = 8;
/// One Opus packet at most (RFC 6716: 1275 bytes a frame; 20 ms at 64 kbit/s is about 160)
pub const MOST_OPUS: usize = 1275;
const TWICE: u8 = 1;

/// One way's packets: numbered, with the one before kept to go again
#[derive(Default)]
pub struct Packets {
    number: u32,
    before: Option<Bytes>,
}

impl Packets {
    /// The datagram for this Opus packet; `twice`: the one before goes too, if
    /// it fits in `max` (the line's datagram size)
    pub fn datagram(&mut self, kind: u8, opus: &[u8], twice: bool, max: usize) -> Option<Bytes> {
        if opus.is_empty() || opus.len() > MOST_OPUS || HEADER + opus.len() > max {
            return None;
        }
        self.number = self.number.wrapping_add(1).max(1);
        let before = self.before.replace(Bytes::copy_from_slice(opus)).filter(|b| twice && HEADER + opus.len() + b.len() <= max);
        let mut d = BytesMut::with_capacity(HEADER + opus.len() + before.as_ref().map_or(0, |b| b.len()));
        d.put_u8(kind);
        d.put_u8(if before.is_some() { TWICE } else { 0 });
        d.put_u16(opus.len() as u16);
        d.put_u32(self.number);
        d.put_slice(opus);
        if let Some(b) = before {
            d.put_slice(&b);
        }
        Some(d.freeze())
    }
}

/// A datagram of this kind, read: its number, this packet, and the one before if it came along
pub fn read(kind: u8, d: &[u8]) -> Option<(u32, &[u8], Option<&[u8]>)> {
    if d.len() < HEADER + 1 || d[0] != kind || d[1] & !TWICE != 0 {
        return None;
    }
    let len = u16::from_be_bytes([d[2], d[3]]) as usize;
    let number = u32::from_be_bytes([d[4], d[5], d[6], d[7]]);
    let rest = &d[HEADER..];
    if number == 0 || len == 0 || len > MOST_OPUS || len > rest.len() {
        return None;
    }
    let (this, before) = rest.split_at(len);
    match (d[1] & TWICE != 0, before.len()) {
        (false, 0) => Some((number, this, None)),
        (true, 1..=MOST_OPUS) => Some((number, this, Some(before))),
        _ => None,
    }
}

/// The picture's datagrams, held here and given to QUIC a little at a time
/// while there's sound, so a sound datagram never waits behind a whole key
/// frame in QUIC's own queue (which sends in the order given): "on a slow
/// line, the picture gives way, the sound doesn't".
#[derive(Default)]
pub struct Pacer {
    queue: VecDeque<Bytes>,
    waiting: usize,
    /// QUIC's room for datagrams when nothing is in it (the most seen)
    room: usize,
}

impl Pacer {
    pub fn push(&mut self, packets: Vec<Bytes>) {
        for p in packets {
            self.waiting += p.len();
            self.queue.push_back(p);
        }
    }

    /// Bytes held here
    pub fn waiting(&self) -> usize {
        self.waiting
    }

    /// Bytes in QUIC's own queue now, given its room
    pub fn in_quic(&mut self, space: usize) -> usize {
        self.room = self.room.max(space);
        self.room - space
    }

    /// How much QUIC's queue may hold before a sound datagram would wait too
    /// long behind it: 5 ms at this speed, two datagrams at least
    pub fn low(kbps: u32) -> usize {
        (kbps as usize * 5 / 8).max(2400)
    }

    /// The next datagrams for QUIC while its queue is under `low`; `send`
    /// gives one to QUIC (false: the connection is gone, nothing more goes)
    pub fn feed(&mut self, space: impl Fn() -> usize, mut send: impl FnMut(Bytes) -> bool, low: usize) {
        while let Some(next) = self.queue.front().map(|p| p.len()) {
            let queued = self.in_quic(space());
            if queued > 0 && queued + next > low {
                break;
            }
            let p = self.queue.pop_front().unwrap();
            self.waiting -= p.len();
            if !send(p) {
                self.queue.clear();
                self.waiting = 0;
                break;
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn numbered_with_the_one_before_on_a_lossy_line() {
        let mut p = Packets::default();
        let a = p.datagram(SOUND, b"first", false, 1200).unwrap();
        assert_eq!(read(SOUND, &a), Some((1, &b"first"[..], None)));
        let b = p.datagram(SOUND, b"second", true, 1200).unwrap();
        assert_eq!(read(SOUND, &b), Some((2, &b"second"[..], Some(&b"first"[..]))));
        // too big for both: this one alone
        let c = p.datagram(SOUND, &[7u8; 1000], true, 1012).unwrap();
        assert_eq!(read(SOUND, &c).map(|(n, t, b)| (n, t.len(), b.is_none())), Some((3, 1000, true)));
        // never one too big for the line, or empty
        assert!(p.datagram(SOUND, &[1u8; 1300], false, 1400).is_none());
        assert!(p.datagram(SOUND, b"", false, 1200).is_none());
        assert!(p.datagram(SOUND, b"x", false, 8).is_none());
    }

    #[test]
    fn only_well_made_datagrams_are_read() {
        let mut p = Packets::default();
        let d = p.datagram(MIC, b"hello", false, 1200).unwrap();
        assert!(read(SOUND, &d).is_none(), "another kind");
        assert!(read(MIC, &d[..HEADER]).is_none());
        let mut bad = d.to_vec();
        bad[1] = 0x80;
        assert!(read(MIC, &bad).is_none(), "unknown flags");
        let mut bad = d.to_vec();
        bad[2..4].copy_from_slice(&999u16.to_be_bytes());
        assert!(read(MIC, &bad).is_none(), "longer than it is");
        let mut bad = d.to_vec();
        bad.push(1);
        assert!(read(MIC, &bad).is_none(), "something after it without the flag");
        let mut bad = d.to_vec();
        bad[4..8].copy_from_slice(&0u32.to_be_bytes());
        assert!(read(MIC, &bad).is_none(), "number 0");
        let mut bad = d.to_vec();
        bad[1] = 1;
        assert!(read(MIC, &bad).is_none(), "the flag and nothing after");
    }

    #[test]
    fn the_picture_waits_its_turn() {
        let mut pacer = Pacer::default();
        let space = std::cell::Cell::new(10_000usize);
        let sent = std::cell::RefCell::new(Vec::new());
        pacer.in_quic(space.get());
        pacer.push((0..10).map(|i| Bytes::from(vec![i as u8; 1000])).collect());
        assert_eq!(pacer.waiting(), 10_000);
        pacer.feed(|| space.get(), |p| { space.set(space.get() - p.len()); sent.borrow_mut().push(p); true }, 2400);
        // two at once (the first goes even past `low`; then whatever fits under it)
        assert_eq!(sent.borrow().len(), 2);
        assert_eq!(pacer.waiting(), 8_000);
        // QUIC sent them: the next go
        space.set(10_000);
        pacer.feed(|| space.get(), |p| { space.set(space.get() - p.len()); sent.borrow_mut().push(p); true }, 2400);
        assert_eq!(sent.borrow().len(), 4);
        // the connection gone: nothing more is held
        space.set(10_000);
        pacer.feed(|| space.get(), |_| false, 2400);
        assert_eq!(pacer.waiting(), 0);
        assert_eq!(Pacer::low(100_000), 62_500);
        assert_eq!(Pacer::low(1000), 2400);
    }
}
