//! The picture as QUIC datagrams (sealed like everything else), with spares:
//! a frame is cut into equal fragments that each fit one datagram, and for
//! every `group` of them one more datagram, the XOR of the group, so one lost
//! fragment in a group is made again without waiting for anything. How many
//! spares follows the loss the app reports (rate.rs): none on a clean line,
//! about 1 in 3 at 10% loss. A frame that still can't be made whole is given
//! up after a short wait; the next frames still show, and the Zirah is asked
//! to refresh the picture (CONTRACT.md, "The picture").
//!
//! A datagram: 18 bytes of header, then the fragment (or spare).
//!   0  kind     1 fragment, 2 spare
//!   1  flags    bit 0: key frame
//!   2  group    fragments per spare (0: no spares)
//!   3  feed     the app's window it's for (0 its own; 1…3 its others, full
//!               screen on a computer with more screens: CONTRACT.md "Several screens")
//!   4  frame    u32, counting up from 1
//!   8  index    u16: the fragment's number, or the spare's group
//!   10 count    u16: fragments in the frame
//!   12 size     u16: every fragment's size but the last's
//!   14 length   u32: the frame's length
use bytes::{BufMut, Bytes, BytesMut};
use std::collections::BTreeMap;
use std::time::{Duration, Instant};

pub const HEADER: usize = 18;
const FRAGMENT: u8 = 1;
const SPARE: u8 = 2;

/// The datagrams of one frame
pub fn packets(frame: u32, key: bool, payload: &[u8], max_datagram: usize, group: u8) -> Vec<Bytes> {
    packets_for(0, frame, key, payload, max_datagram, group)
}

/// The same for one of the app's windows (frames count from 1 in each)
pub fn packets_for(feed: u8, frame: u32, key: bool, payload: &[u8], max_datagram: usize, group: u8) -> Vec<Bytes> {
    let size = max_datagram.saturating_sub(HEADER).clamp(64, u16::MAX as usize);
    let count = payload.len().div_ceil(size).max(1);
    let count16 = count.min(u16::MAX as usize) as u16;
    let mut out = Vec::with_capacity(count + count / (group.max(1) as usize) + 1);
    let head = |kind: u8, index: u16, len: usize| {
        let mut b = BytesMut::with_capacity(HEADER + len);
        b.put_u8(kind);
        b.put_u8(key as u8);
        b.put_u8(group);
        b.put_u8(feed);
        b.put_u32(frame);
        b.put_u16(index);
        b.put_u16(count16);
        b.put_u16(size as u16);
        b.put_u32(payload.len() as u32);
        b
    };
    for i in 0..count {
        let part = &payload[(i * size).min(payload.len())..((i + 1) * size).min(payload.len())];
        let mut b = head(FRAGMENT, i as u16, part.len());
        b.put_slice(part);
        out.push(b.freeze());
    }
    // A frame of one datagram gets its spare (a copy) only on a line that loses
    // 1 in 20 or more: below that, a whole frame now and then after a loss costs
    // far less than sending every small change twice
    if group > 0 && (count > 1 || group <= 4) {
        let g = group as usize;
        for (gi, start) in (0..count).step_by(g).enumerate() {
            // As long as the group's longest part, its first (a short frame's
            // spare isn't a whole datagram)
            let len = size.min(payload.len().saturating_sub(start * size)).max(1);
            let mut spare = vec![0u8; len];
            for i in start..(start + g).min(count) {
                let part = &payload[(i * size).min(payload.len())..((i + 1) * size).min(payload.len())];
                for (s, p) in spare.iter_mut().zip(part) {
                    *s ^= p;
                }
            }
            let mut b = head(SPARE, gi as u16, len);
            b.put_slice(&spare);
            out.push(b.freeze());
        }
    }
    out
}

/// The app's window a datagram is for (its header's byte 3; 0 for one too short)
pub fn feed(d: &[u8]) -> u8 {
    if d.len() < HEADER {
        0
    } else {
        d[3]
    }
}

/// A whole frame, as it came
pub struct Frame {
    pub number: u32,
    pub key: bool,
    pub data: Vec<u8>,
}

struct Partial {
    key: bool,
    group: u8,
    count: usize,
    size: usize,
    length: usize,
    parts: Vec<Option<Vec<u8>>>,
    spares: BTreeMap<usize, Vec<u8>>,
    have: usize,
    first: Instant,
}

impl Partial {
    fn part_len(&self, i: usize) -> usize {
        if i + 1 < self.count {
            self.size
        } else {
            self.length - self.size * (self.count - 1)
        }
    }

    fn mend(&mut self) -> usize {
        // A group missing one fragment, with its spare: XOR the rest out of it
        if self.group == 0 {
            return 0;
        }
        let g = self.group as usize;
        let mut mended = 0;
        let groups: Vec<usize> = self.spares.keys().copied().collect();
        for gi in groups {
            let (start, end) = (gi * g, ((gi + 1) * g).min(self.count));
            if start >= self.count {
                continue;
            }
            let missing: Vec<usize> = (start..end).filter(|&i| self.parts[i].is_none()).collect();
            if missing.len() != 1 {
                continue;
            }
            let mut spare = self.spares.remove(&gi).unwrap();
            for i in start..end {
                if let Some(p) = &self.parts[i] {
                    for (s, b) in spare.iter_mut().zip(p) {
                        *s ^= b;
                    }
                }
            }
            let m = missing[0];
            spare.truncate(self.part_len(m));
            self.parts[m] = Some(spare);
            self.have += 1;
            mended += 1;
        }
        mended
    }
}

#[derive(Default, Clone, Copy, Debug)]
pub struct Counts {
    pub frames: u32,
    pub lost_frames: u32,
    pub fragments: u32,
    pub lost_fragments: u32,
    pub mended: u32,
    pub bytes: u64,
}

/// The app's side: datagrams in, whole frames out, in order
pub struct Reassembler {
    partial: BTreeMap<u32, Partial>,
    done: BTreeMap<u32, Frame>,
    next: u32,           // the next frame to hand out (0: not started yet)
    pub counts: Counts,  // since the last take_counts()
    pub wait: Duration,  // how long a frame may stay unfinished once a later one is whole
}

impl Default for Reassembler {
    fn default() -> Self {
        Self { partial: BTreeMap::new(), done: BTreeMap::new(), next: 0, counts: Counts::default(), wait: Duration::from_millis(80) }
    }
}

impl Reassembler {
    pub fn take_counts(&mut self) -> Counts {
        std::mem::take(&mut self.counts)
    }

    /// A datagram; then `ready()` for frames
    pub fn push(&mut self, d: &[u8], now: Instant) {
        if d.len() < HEADER {
            return;
        }
        self.counts.bytes += d.len() as u64;
        let kind = d[0];
        let key = d[1] & 1 != 0;
        let group = d[2];
        let frame = u32::from_be_bytes([d[4], d[5], d[6], d[7]]);
        let index = u16::from_be_bytes([d[8], d[9]]) as usize;
        let count = u16::from_be_bytes([d[10], d[11]]) as usize;
        let size = u16::from_be_bytes([d[12], d[13]]) as usize;
        let length = u32::from_be_bytes([d[14], d[15], d[16], d[17]]) as usize;
        let body = &d[HEADER..];
        if frame == 0 || count == 0 || size == 0 || length > size * count || (count > 1 && length <= size * (count - 1)) || (self.next != 0 && frame < self.next) || self.done.contains_key(&frame) {
            return;
        }
        if self.next == 0 {
            self.next = frame;
        }
        let p = self.partial.entry(frame).or_insert_with(|| Partial {
            key,
            group,
            count,
            size,
            length,
            parts: vec![None; count],
            spares: BTreeMap::new(),
            have: 0,
            first: now,
        });
        if p.count != count || p.size != size || p.length != length {
            return;
        }
        match kind {
            FRAGMENT if index < count && p.parts[index].is_none() && body.len() == p.part_len(index) => {
                p.parts[index] = Some(body.to_vec());
                p.have += 1;
                self.counts.fragments += 1;
            }
            SPARE if p.group > 0 && index * (p.group as usize) < count && body.len() == p.part_len(index * (p.group as usize)).max(1) => {
                p.spares.insert(index, body.to_vec());
            }
            _ => return,
        }
        let mended = p.mend() as u32;
        self.counts.mended += mended;
        if p.have == p.count {
            let p = self.partial.remove(&frame).unwrap();
            let mut data = Vec::with_capacity(p.length);
            for part in p.parts.into_iter().flatten() {
                data.extend_from_slice(&part);
            }
            self.done.insert(frame, Frame { number: frame, key: p.key, data });
        }
    }

    /// Whole frames to show, in order; and how many were given up on before them
    pub fn ready(&mut self, now: Instant) -> (Vec<Frame>, u32) {
        let mut out = Vec::new();
        let mut lost = 0;
        loop {
            if let Some(f) = self.done.remove(&self.next) {
                self.next = self.next.wrapping_add(1);
                self.counts.frames += 1;
                out.push(f);
                continue;
            }
            // The next one isn't whole: give it up once a later one is and it has waited long enough
            let Some((&later, _)) = self.done.iter().next() else { break };
            let waited = self.partial.get(&self.next).map(|p| now.duration_since(p.first) >= self.wait).unwrap_or(true);
            if later > self.next && waited {
                // (none of it came: on a slow line most frames are one datagram, and
                // that one lost is loss too, or spares would never be sent for it)
                self.counts.lost_fragments += self.partial.remove(&self.next).map_or(1, |p| (p.count - p.have) as u32);
                self.counts.lost_frames += 1;
                lost += 1;
                self.next = self.next.wrapping_add(1);
                continue;
            }
            break;
        }
        // Never more than a second of unfinished ones
        let old: Vec<u32> = self.partial.iter().filter(|(_, p)| now.duration_since(p.first) > Duration::from_secs(1)).map(|(&n, _)| n).collect();
        for n in old {
            if let Some(p) = self.partial.remove(&n) {
                self.counts.lost_fragments += (p.count - p.have) as u32;
            }
            if n >= self.next {
                self.counts.lost_frames += 1;
                lost += 1;
                self.next = n.wrapping_add(1);
            }
        }
        (out, lost)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn frame(n: usize) -> Vec<u8> {
        (0..n).map(|i| (i * 31 % 251) as u8).collect()
    }

    #[test]
    fn whole_and_mended() {
        let data = frame(10_000);
        let ps = packets(1, true, &data, 1200, 3);
        let now = Instant::now();
        let mut r = Reassembler::default();
        // lose one fragment of each group: every one mended by its spare
        for (i, p) in ps.iter().enumerate() {
            if p[0] == FRAGMENT && i % 3 == 1 {
                continue;
            }
            r.push(p, now);
        }
        let (got, lost) = r.ready(now);
        assert_eq!(lost, 0);
        assert_eq!(got.len(), 1);
        assert_eq!(got[0].data, data);
        assert!(got[0].key);
        assert!(r.counts.mended > 0);
    }

    #[test]
    fn small_frames_spares() {
        // One datagram: no spare at 1 in 10 (group 10), a copy as long as the
        // frame at 1 in 3 (group 3), which mends it when the frame is lost
        let data = frame(300);
        assert_eq!(packets(1, false, &data, 1200, 10).len(), 1);
        let ps = packets(1, false, &data, 1200, 3);
        assert_eq!(ps.len(), 2);
        assert_eq!(ps[1].len(), HEADER + 300);
        let now = Instant::now();
        let mut r = Reassembler::default();
        r.push(&ps[1], now);
        let (got, lost) = r.ready(now);
        assert_eq!((got.len(), lost), (1, 0));
        assert_eq!(got[0].data, data);
        // a last group of only the short last part: its spare is as long as that part
        let size = 1200 - HEADER;
        let ps = packets(2, true, &frame(size * 3 + 100), 1200, 3);
        let spares: Vec<usize> = ps.iter().filter(|p| p[0] == SPARE).map(|p| p.len() - HEADER).collect();
        assert_eq!(spares, vec![size, 100]);
    }

    #[test]
    fn given_up_then_next() {
        let now = Instant::now();
        let mut r = Reassembler::default();
        let a = packets(1, true, &frame(5000), 1200, 0);
        let b = packets(2, false, &frame(300), 1200, 0);
        r.push(&a[0], now);
        for p in &b {
            r.push(p, now);
        }
        assert_eq!(r.ready(now).0.len(), 0);
        let (got, lost) = r.ready(now + Duration::from_millis(200));
        assert_eq!(lost, 1);
        assert_eq!(got.len(), 1);
        assert_eq!(got[0].number, 2);
        assert_eq!(got[0].data, frame(300));
    }

    #[test]
    fn a_frame_lost_whole_is_loss() {
        // Frame 2, one datagram, never came: one fragment lost, for the spares
        let now = Instant::now();
        let mut r = Reassembler::default();
        for n in [1u32, 3] {
            for p in packets(n, n == 1, &frame(300), 1200, 0) {
                r.push(&p, now);
            }
        }
        let (got, lost) = r.ready(now);
        assert_eq!((got.len(), lost), (2, 1));
        let c = r.take_counts();
        assert_eq!((c.fragments, c.lost_fragments), (2, 1));
    }
}
