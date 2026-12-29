//! How fast to send (pick 1: rate control that follows the delay, as
//! WebRTC's does): it slows down as soon as the trip gets longer than the
//! line's own (a router's queue is filling), well before packets are lost;
//! it takes loss up to about 1 in 10 as weather, not as a sign to slow, and
//! answers it with spares instead. It speeds up a little at a time while the
//! trip stays short and what's sent gets there.
use std::collections::VecDeque;
use std::time::{Duration, Instant};

pub const LOWEST_KBPS: u32 = 150;
pub const HIGHEST_KBPS: u32 = 40_000;
pub const START_KBPS: u32 = 2_500;

pub struct Rate {
    pub kbps: u32,
    rtts: VecDeque<(Instant, Duration)>,
    pub loss: f64,      // fragments lost before mending, smoothed (0..1)
    last_change: Instant,
    pub queue_ms: u32,
}

impl Default for Rate {
    fn default() -> Self {
        Self { kbps: START_KBPS, rtts: VecDeque::new(), loss: 0.0, last_change: Instant::now(), queue_ms: 0 }
    }
}

impl Rate {
    /// The shortest trip in the last 10 seconds: the line's own
    pub fn base_rtt(&self) -> Duration {
        self.rtts.iter().map(|(_, r)| *r).min().unwrap_or(Duration::from_millis(50))
    }

    /// The app's report: what arrived in `interval` (bytes, fragments, and
    /// fragments missing before mending), with the trip as QUIC measures it now.
    /// Returns the new rate when it changed enough to tell the encoder.
    pub fn feedback(&mut self, now: Instant, rtt: Duration, interval: Duration, bytes: u64, fragments: u32, missing: u32) -> Option<u32> {
        self.rtts.push_back((now, rtt));
        while self.rtts.front().is_some_and(|(t, _)| now.duration_since(*t) > Duration::from_secs(10)) {
            self.rtts.pop_front();
        }
        let total = fragments + missing;
        if total > 0 {
            let l = missing as f64 / total as f64;
            self.loss = 0.8 * self.loss + 0.2 * l;
        }
        let secs = interval.as_secs_f64().max(0.02);
        let delivered = (bytes as f64 * 8.0 / 1000.0 / secs) as u32;
        let base = self.base_rtt();
        let queue = rtt.saturating_sub(base);
        self.queue_ms = queue.as_millis() as u32;
        let before = self.kbps;
        let limit = Duration::from_millis(25).max(base / 4);
        if queue > limit {
            // A queue is building: below what got through, at once
            let got = if delivered > 0 { delivered.min(self.kbps) } else { self.kbps };
            self.kbps = (got as f64 * 0.85) as u32;
            self.last_change = now;
        } else if now.duration_since(self.last_change) >= Duration::from_millis(250) && delivered as f64 >= 0.7 * self.kbps as f64 {
            // Short trip, and what we sent got there: a little more
            self.kbps = (self.kbps as f64 * 1.08) as u32 + 20;
            self.last_change = now;
        }
        if self.loss > 0.12 {
            // More than weather: some of it is ours
            self.kbps = (self.kbps as f64 * 0.92) as u32;
        }
        self.kbps = self.kbps.clamp(LOWEST_KBPS, HIGHEST_KBPS);
        let moved = (self.kbps as f64 - before as f64).abs() / before.max(1) as f64;
        (moved >= 0.04).then_some(self.kbps)
    }

    /// Fragments per spare for the loss seen (0: no spares)
    pub fn group(&self) -> u8 {
        match self.loss {
            l if l < 0.003 => 0,
            l if l < 0.02 => 10,
            l if l < 0.05 => 5,
            l if l < 0.08 => 4,
            _ => 3,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn slows_for_a_queue_and_comes_back() {
        let mut r = Rate::default();
        let t0 = Instant::now();
        let ms = Duration::from_millis;
        // a clean 40 ms line, everything arriving
        for i in 0..20 {
            r.feedback(t0 + ms(i * 300), ms(40), ms(300), (r.kbps as u64) * 1000 / 8 * 3 / 10, 100, 0);
        }
        let fast = r.kbps;
        assert!(fast > START_KBPS);
        // the trip grows by 60 ms: down at once
        r.feedback(t0 + ms(7000), ms(100), ms(300), 1_000_000 / 8 * 3 / 10, 100, 0);
        assert!(r.kbps < fast);
        assert!(r.kbps <= 1000);
        // 5% loss alone is weather: spares, not slower
        let before = r.kbps;
        for i in 0..10 {
            r.feedback(t0 + ms(7300 + i * 300), ms(40), ms(300), (r.kbps as u64) * 1000 / 8 * 3 / 10, 95, 5);
        }
        assert!(r.kbps >= before);
        assert!(r.group() >= 4 && r.group() <= 10);
    }
}
