//! How fast to send (pick 1: rate control that follows the delay, as
//! WebRTC's does): it slows down as soon as the trip stays longer than the
//! line's own (a router's queue is filling), well before packets are lost;
//! it takes loss up to about 1 in 10 as weather, not as a sign to slow, and
//! answers it with spares instead. It speeds up a little at a time while the
//! trip stays short and what's sent gets there.
//!
//! What it never takes as a sign to slow (31 Dec 2026: a Mac on Wi-Fi saw the
//! aim sink to the lowest within seconds of a still screen and stay there,
//! and the picture stayed blurry):
//!  - a trip that's long for a moment. Wi-Fi bumps by 40–80 ms now and then;
//!    a queue counts when the trip stays long for 0.3 s, or is very long;
//!  - a long trip while little is sent. A still screen sends a few kbit/s,
//!    and a Wi-Fi radio dozes between them: that wait isn't a queue of ours,
//!    and what got through then says nothing about the line. The aim holds;
//!  - loss among a still screen's few fragments.
//!
//! What got through is what the app received as datagrams (its FEEDBACK) and
//! the exact tiles the app has (door.rs counts those: the app's report
//! doesn't). A cut goes below what got through while the queue was there
//! (its 0.3 s), never below one report's 100 ms of it.
//!
//! How fast it goes up (1 Jan 2027: a Mac and a Zirah on one home network, a
//! 5 ms trip and nothing lost, and a window dragged across went at 6 or 7
//! pictures a second: the aim stood at 2.5 Mbit/s all along, as a desktop
//! is busy in bursts of a fraction of a second and the aim only went up 8% a
//! quarter of a second while a whole second was busy): while the screen has
//! had to wait for the aim for 0.2 s (door.rs tells `held_back`), the trip
//! stays the line's own to within a few milliseconds and 40% of the aim or
//! more gets through, a quarter more every report. Otherwise, while the
//! screen waits for the aim or the aim is nearly used, 8% a quarter of a
//! second, as before. Not quickly again below half the aim a queue last came
//! at (`ceiling`), for a minute. (Quickly while the trip merely stays under
//! the queue's limit took a 4 Mbit/s line to an aim of 8 Mbit/s in the test
//! machine: the screen's frames and tiles, sized for the aim, then stood
//! in the line's queue for most of a second)
use std::collections::VecDeque;
use std::time::{Duration, Instant};

pub const LOWEST_KBPS: u32 = 150;
pub const HIGHEST_KBPS: u32 = 40_000;
pub const START_KBPS: u32 = 2_500;

/// What got through and what was sent: over this long
const WINDOW: Duration = Duration::from_secs(1);
/// A queue counts when the trip has stayed long this long…
const LASTING: Duration = Duration::from_millis(300);
/// …or at once when it's this much longer than the line's own
const STRONG: Duration = Duration::from_millis(150);
/// Less than this share of the aim sent: the screen is still, or nearly
const STILL: f64 = 0.1;
/// Waiting for the aim this long: the screen wants more than the aim gives…
const BUSY: Duration = Duration::from_millis(200);
/// …with no longer than this between the frames that waited (a screen at 5
/// frames a second has a report without one now and then)
const GAP: Duration = Duration::from_millis(250);
/// Going up quickly: this much more a report…
const QUICKLY: f64 = 1.25;
/// …while the trip is the line's own to within this (or an eighth of it)…
const QUIET: Duration = Duration::from_millis(8);
/// …at least this share of the aim got through in the last 0.3 s (x264
/// makes a frame of the aim's share of one of its 30 a second: a screen at
/// 18 frames sends 60% of the aim, one at 9 frames 30%, and then the line
/// has only shown it carries that much)…
const SHOWN: f64 = 0.4;
/// …and it's below this share of the aim a queue last came at (or none came for this long)
const NEAR: f64 = 0.5;
const FORGET: Duration = Duration::from_secs(60);
/// Handed to QUIC and not yet sent: this long at the aim, lasting, is a queue…
const BACKED_MS: f64 = 150.0;
/// …and going up waits till it's under this (a frame's worth goes out at once)
const EMPTY_MS: f64 = 40.0;

struct Report {
    at: Instant,
    rtt: Duration,
    interval: Duration,
    got: u64,
    sent: u64,
}

pub struct Rate {
    pub kbps: u32,
    rtts: VecDeque<(Instant, Duration)>,
    reports: VecDeque<Report>,
    pub loss: f64,      // fragments lost before mending, in the last 5 seconds (0..1)
    lost: VecDeque<(Instant, u32, u32)>,   // the reports in those 5 seconds: fragments, missing
    last_change: Instant,
    last_cut: Option<Instant>,   // when it last slowed for a queue
    last_loss_cut: Option<Instant>,
    pub queue_ms: u32,
    pub got_kbps: u32,    // what got through, over the last second
    pub sent_kbps: u32,   // what was sent, the same
    pub trip_ms: u32,     // the last trip it was given (for the stats)
    held: bool,                   // the screen waited for the aim since the last report
    busy_since: Option<Instant>,  // …and since when, in reports GAP apart at most
    last_held: Option<Instant>,
    held_reports: u32,
    ceiling: Option<(u32, Instant)>,   // the aim when the last queue came, and when
    /// Bytes handed to QUIC and not yet sent, at this report (door.rs)
    pub backlog: u64,
    last_backlog: u64,
    backed_since: Option<Instant>,
}

impl Default for Rate {
    fn default() -> Self {
        Self {
            kbps: START_KBPS,
            rtts: VecDeque::new(),
            reports: VecDeque::new(),
            loss: 0.0,
            lost: VecDeque::new(),
            last_change: Instant::now(),
            last_cut: None,
            last_loss_cut: None,
            queue_ms: 0,
            got_kbps: 0,
            sent_kbps: 0,
            trip_ms: 0,
            held: false,
            busy_since: None,
            last_held: None,
            held_reports: 0,
            ceiling: None,
            backlog: 0,
            last_backlog: 0,
            backed_since: None,
        }
    }
}

impl Rate {
    /// A frame of the screen's has to wait for the aim (the budget in door.rs is spent)
    pub fn held_back(&mut self) {
        self.held = true;
    }

    /// The shortest trip in the last 10 seconds: the line's own
    pub fn base_rtt(&self) -> Duration {
        self.rtts.iter().map(|(_, r)| *r).min().unwrap_or(Duration::from_millis(50))
    }

    /// One report of the app's, every 100 ms or so: what got through in
    /// `interval` (bytes: its datagrams and the tiles it has; fragments, and
    /// fragments missing before mending) and what was sent meanwhile, with the
    /// trip since the report before (trips.rs: the shortest the acks showed,
    /// not QUIC's smoothed round trip, which a Wi-Fi bump stays in). Returns
    /// the new rate when it changed enough to tell the encoder.
    #[allow(clippy::too_many_arguments)]
    pub fn feedback(&mut self, now: Instant, rtt: Duration, interval: Duration, got: u64, sent: u64, fragments: u32, missing: u32) -> Option<u32> {
        self.rtts.push_back((now, rtt));
        while self.rtts.front().is_some_and(|(t, _)| now.duration_since(*t) > Duration::from_secs(10)) {
            self.rtts.pop_front();
        }
        // Loss over 5 seconds, not per report: on a slow line a report has a few
        // fragments, and one lost in a hundred would come and go before spares did
        self.lost.push_back((now, fragments, missing));
        while self.lost.front().is_some_and(|(t, _, _)| now.duration_since(*t) > Duration::from_secs(5)) {
            self.lost.pop_front();
        }
        let (arrived, gone) = self.lost.iter().fold((0u64, 0u64), |(g, m), (_, f, l)| (g + *f as u64, m + *l as u64));
        if arrived + gone > 0 {
            self.loss = gone as f64 / (arrived + gone) as f64;
        }
        self.reports.push_back(Report { at: now, rtt, interval: interval.max(Duration::from_millis(20)), got, sent });
        while self.reports.front().is_some_and(|r| now.duration_since(r.at) > WINDOW) {
            self.reports.pop_front();
        }
        let span = self.reports.iter().map(|r| r.interval).sum::<Duration>().as_secs_f64().max(0.1);
        let kbps_of = |bytes: u64| (bytes as f64 * 8.0 / 1000.0 / span) as u32;
        let delivered = kbps_of(self.reports.iter().map(|r| r.got).sum());
        let sending = kbps_of(self.reports.iter().map(|r| r.sent).sum());
        self.got_kbps = delivered;
        self.sent_kbps = sending;

        let base = self.base_rtt();
        let queue = rtt.saturating_sub(base);
        self.queue_ms = queue.as_millis() as u32;
        // A queue counts past max(25 ms, a quarter of the line's own trip), and
        // two packets' time more: a packet of 1200 bytes takes 9.6 ms on
        // 1 Mbit/s, and the app may hold its ack back for the next one (31 Dec
        // 2026: on 1 Mbit/s the trip stood 13–44 ms past the line's own with
        // nothing queued, so 25 ms alone kept cutting and never let it go up)
        let packet = Duration::from_secs_f64(1200.0 * 8.0 / 1000.0 / self.kbps.max(1) as f64);
        let limit = Duration::from_millis(25).max(base / 4) + packet * 2;
        // The last 0.3 s: the trip's shortest in it, once there are reports
        // that far back (a bump comes and goes within it), the trip at its
        // start, and what got through in it
        let recent: Vec<&Report> = self.reports.iter().filter(|r| now.duration_since(r.at) <= LASTING).collect();
        let oldest = recent.first().map(|r| now.duration_since(r.at)).unwrap_or_default();
        let long_enough = oldest >= LASTING * 2 / 3;
        let shortest = recent.iter().map(|r| r.rtt).min().unwrap_or(rtt);
        let lasting = if long_enough { shortest.saturating_sub(base) } else { Duration::ZERO };
        // Waiting in QUIC itself: its own speed (its congestion window) below the
        // aim, and the trip doesn't show it, as nothing waiting there is on the
        // line yet. For 0.3 s, and not going down: a queue as any other
        // (seen by the credit gate only until 1 Jan 2027, at 3 MiB: seconds)
        let backlog_ms = self.backlog as f64 * 8.0 / self.kbps.max(1) as f64;
        let backed = backlog_ms >= BACKED_MS && self.backlog as f64 >= 0.9 * self.last_backlog as f64;
        self.last_backlog = self.backlog;
        if backed {
            self.backed_since = self.backed_since.or(Some(now));
        } else if backlog_ms < BACKED_MS {
            self.backed_since = None;
        }
        let stuck = backed && self.backed_since.is_some_and(|t| now.duration_since(t) >= LASTING);
        let queued = lasting > limit || queue > STRONG.max(limit * 4) || stuck;
        // (going down: the trip shorter than 0.3 s ago, by more than its jitter)
        let draining = long_enough && recent.first().is_some_and(|r| rtt + Duration::from_millis(5) < r.rtt);
        let recent_span = recent.iter().map(|r| r.interval).sum::<Duration>().as_secs_f64().max(0.02);
        let got_lately = (recent.iter().map(|r| r.got).sum::<u64>() as f64 * 8.0 / 1000.0 / recent_span) as u32;
        let sent_lately = (recent.iter().map(|r| r.sent).sum::<u64>() as f64 * 8.0 / 1000.0 / recent_span) as u32;
        // Sending next to nothing: a queue now isn't ours, and what got through
        // isn't the line's speed. Hold
        let still = (sending as f64) < STILL * self.kbps as f64;
        // Held back by the aim for BUSY, in more than one report: the screen wants more
        if std::mem::take(&mut self.held) {
            self.last_held = Some(now);
            self.busy_since = self.busy_since.or(Some(now));
            self.held_reports += 1;
        } else if self.last_held.is_none_or(|t| now.duration_since(t) > GAP) {
            self.busy_since = None;
            self.held_reports = 0;
        }
        let busy = self.held_reports >= 2 && self.busy_since.is_some_and(|t| now.duration_since(t) >= BUSY);

        let before = self.kbps;
        if queued && !still {
            // Again only once the last cut had time to show, and not while the
            // queue is going down (it takes a while to empty)
            let again = self.last_cut.is_none_or(|t| now.duration_since(t) >= (rtt + Duration::from_millis(200)).max(Duration::from_millis(500)) && !draining);
            // Nor for a queue the aim can't have made: more gets through than
            // the aim (and room for headers and spares). What was handed to
            // QUIC before a cut, still going out, or someone else's traffic:
            // slowing again wouldn't empty it sooner (31 Dec 2026: on 1 Mbit/s
            // a second cut, 419 → 356, while 986 kbit/s got through)
            let ours = got_lately == 0 || (got_lately as f64) < 1.3 * self.kbps as f64;
            if again && ours {
                // A queue is building: below what got through while it was there
                let got = if got_lately > 0 { got_lately.min(self.kbps) } else { self.kbps };
                // Everything sent got there, and well below the aim was sent: the
                // line keeps up, and the queue is the frames' own time on it (each
                // is sized by the aim). Smaller frames, not the speed of what got
                // through (1 Jan 2027: a screen at 9 frames a second on 4 Mbit/s
                // sent 2 Mbit/s, and each cut to below that took the aim to 1.5)
                let bursts = got_lately > 0 && got_lately as f64 >= 0.9 * sent_lately as f64 && (sent_lately as f64) < 0.7 * self.kbps as f64;
                self.ceiling = Some((self.kbps, now));
                self.kbps = if bursts { (self.kbps as f64 * 0.7).max(got as f64 * 0.85) as u32 } else { (got as f64 * 0.85) as u32 };
                self.last_change = now;
                self.last_cut = Some(now);
            }
        } else if !queued && queue <= limit && self.last_cut.is_none_or(|t| now.duration_since(t) >= Duration::from_secs(1)) {
            // (a queue seen long ago, or well below the aim now, says little of the line)
            if self.ceiling.is_some_and(|(c, at)| now.duration_since(at) >= FORGET || self.kbps > c) {
                self.ceiling = None;
            }
            let far = self.ceiling.is_none_or(|(c, _)| (self.kbps as f64) < NEAR * c as f64);
            // (and a screen that only waits goes no nearer than this to it: a
            // screen with few frames sends a share of the aim, so the line
            // never fills, and the frames grew till each took 0.1 s on the line)
            let below = self.ceiling.is_none_or(|(c, _)| (self.kbps as f64) < 0.9 * c as f64);
            let quiet_for = QUIET.max(base / 8);
            // (and nothing much waits in QUIC: what's sent goes out as it's sent)
            let quiet = queue <= quiet_for && (!long_enough || lasting <= quiet_for) && backlog_ms < EMPTY_MS;
            let shown = delivered.max(got_lately) as f64 >= SHOWN * self.kbps as f64;
            let since = now.duration_since(self.last_change);
            if busy && far && quiet && shown && since >= Duration::from_millis(90) {
                // The line's own trip while the screen waits for the aim, what's
                // sent gets there, and no queue came near: a quarter more (doubles
                // in three reports)
                self.kbps = (self.kbps as f64 * QUICKLY) as u32 + 20;
                self.last_change = now;
            } else if since >= Duration::from_millis(250) && backlog_ms < EMPTY_MS * 2.0 && (delivered as f64 >= 0.7 * self.kbps as f64 || busy && (below || shown)) {
                // Short trip, and what we sent got there: a little more
                self.kbps = (self.kbps as f64 * 1.08) as u32 + 20;
                self.last_change = now;
            }
        }
        // More than weather: some of it is ours. Only with enough fragments to
        // tell, while sending, and a step at a time
        if self.loss > 0.12 && arrived + gone >= 100 && !still && self.last_loss_cut.is_none_or(|t| now.duration_since(t) >= Duration::from_millis(500)) {
            self.kbps = (self.kbps as f64 * 0.92) as u32;
            self.last_loss_cut = Some(now);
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

    const fn ms(n: u64) -> Duration {
        Duration::from_millis(n)
    }

    /// Bytes in 100 ms at this many kbit/s
    fn tenth(kbps: u32) -> u64 {
        kbps as u64 * 1000 / 8 / 10
    }

    /// A line of `line` kbit/s that the sender fills up to its aim, for `n`
    /// reports from `t`, the trip `rtt(i)` for each
    fn fill(r: &mut Rate, t: Instant, n: u64, line: u32, rtt: impl Fn(u64) -> Duration) -> Instant {
        for i in 0..n {
            let sent = r.kbps;
            r.held_back();
            r.feedback(t + ms(i * 100), rtt(i), ms(100), tenth(sent.min(line)), tenth(sent), 100, 0);
        }
        t + ms(n * 100)
    }

    #[test]
    fn slows_for_a_queue_and_comes_back() {
        let mut r = Rate::default();
        let t0 = Instant::now();
        // a clean 40 ms line, everything arriving
        let t = fill(&mut r, t0, 60, 40_000, |_| ms(40));
        let fast = r.kbps;
        assert!(fast > START_KBPS);
        // the line is 1 Mbit/s now: the trip grows and stays long, so down to
        // below what gets through
        let t = fill(&mut r, t, 5, 1000, |_| ms(140));
        assert!(r.kbps < fast);
        assert!(r.kbps <= 1000, "{}", r.kbps);
        // 5% loss alone is weather: spares, not slower
        let before = r.kbps;
        for i in 0..10 {
            r.feedback(t + ms(1000 + i * 100), ms(40), ms(100), tenth(r.kbps), tenth(r.kbps), 95, 5);
        }
        assert!(r.kbps >= before);
        assert!(r.group() >= 4 && r.group() <= 10);
    }

    #[test]
    fn wifi_bumps_dont_slow_it() {
        // Busy at the aim on a 5 ms line, and every half second one report
        // whose trip is 40–80 ms longer
        let mut r = Rate::default();
        let t = fill(&mut r, Instant::now(), 30, 40_000, |_| ms(5));
        let up = r.kbps;
        fill(&mut r, t, 100, 40_000, |i| if i % 5 == 4 { ms(5 + 40 + (i % 3) * 20) } else { ms(5) });
        assert!(r.kbps >= up, "{} < {up}", r.kbps);
    }

    #[test]
    fn a_still_screen_holds_the_aim() {
        let mut r = Rate::default();
        let t = fill(&mut r, Instant::now(), 30, 40_000, |_| ms(5));
        let up = r.kbps;
        // Then a still screen: 3 kbit/s of the clock, a few fragments; the trip
        // jumps by up to 300 ms while the Wi-Fi radio dozes, for seconds on end,
        // and a fragment in four is lost
        for i in 0..300u64 {
            let rtt = if (i / 20) % 2 == 1 { ms(5 + 100 + (i % 7) * 30) } else { ms(5 + (i % 4) * 15) };
            r.feedback(t + ms(i * 100), rtt, ms(100), 40, 40, 1 - u32::from(i % 4 == 0), u32::from(i % 4 == 0));
        }
        assert!(r.kbps >= up, "{} < {up}", r.kbps);
    }

    #[test]
    fn a_slow_lines_own_packets_arent_a_queue() {
        // 400 kbit/s used of a 1 Mbit/s line on 66 ms: each packet takes 9.6 ms
        // and the app holds some acks back, so the trip is 6–44 ms past the
        // line's own, never less than 13 ms for 0.3 s. No cut, and up it goes
        let mut r = Rate { kbps: 400, ..Rate::default() };
        let t0 = Instant::now();
        r.feedback(t0, ms(66), ms(100), tenth(400), tenth(400), 50, 0);
        for i in 1..60u64 {
            let rtt = ms(66 + [13, 44, 30, 18, 36, 25][(i % 6) as usize]);
            let k = r.kbps.min(900);
            r.feedback(t0 + ms(i * 100), rtt, ms(100), tenth(k), tenth(k), 50, 0);
        }
        assert!(r.kbps > 600, "{}", r.kbps);
    }

    #[test]
    fn no_second_cut_for_what_is_still_going_out() {
        // A cut from 2500 to 419; QUIC still sends what it was given before,
        // 986 kbit/s get through, and the trip keeps growing for a while: no
        // second cut (it wouldn't empty that any sooner)
        let mut r = Rate { kbps: 419, last_cut: None, ..Rate::default() };
        let t0 = Instant::now();
        r.feedback(t0, ms(66), ms(100), tenth(986), tenth(986), 100, 0);
        for i in 1..12u64 {
            r.feedback(t0 + ms(i * 100), ms(66 + i * 30), ms(100), tenth(986), tenth(986), 100, 0);
        }
        assert!(r.kbps >= 419, "{}", r.kbps);
    }

    #[test]
    fn tiles_count_and_take_it_up() {
        // Nothing moves, but the tiles fill the aim and get there: it goes up
        let mut r = Rate::default();
        let t0 = Instant::now();
        for i in 0..40u64 {
            r.feedback(t0 + ms(i * 100), ms(20), ms(100), tenth(r.kbps) * 9 / 10, tenth(r.kbps), 0, 0);
        }
        assert!(r.kbps > START_KBPS * 2, "{}", r.kbps);
    }

    #[test]
    fn one_cut_for_one_queue_while_it_empties() {
        // 2.5 Mbit/s into a 1 Mbit/s line on 60 ms: one cut to below 1000, then
        // not again while the queue goes down, and up again once it's gone
        let mut r = Rate::default();
        let t0 = Instant::now();
        for i in 0..5u64 {
            r.feedback(t0 + ms(i * 100), ms(60), ms(100), tenth(1000), tenth(r.kbps), 100, 0);
        }
        let mut q = 0u64;
        for i in 5..8u64 {
            q += 120;   // the queue grows by 120 ms a tenth of a second
            r.feedback(t0 + ms(i * 100), ms(60 + q), ms(100), tenth(1000), tenth(r.kbps), 100, 0);
        }
        let cut = r.kbps;
        assert!((700..=900).contains(&cut), "{cut}");
        let mut lowest = cut;
        for i in 8..45u64 {
            q = q.saturating_sub(15);
            r.feedback(t0 + ms(i * 100), ms(60 + q), ms(100), tenth(1000), tenth(r.kbps), 100, 0);
            lowest = lowest.min(r.kbps);
        }
        assert_eq!(lowest, cut);
        assert!(r.kbps > cut, "{} after {cut}", r.kbps);
    }

    #[test]
    fn a_line_that_got_slower_while_partly_used() {
        // The aim is 20 Mbit/s, a quarter of it is used, and the line drops to
        // 4 Mbit/s: a queue, and that's ours: down to below what gets through
        let mut r = Rate { kbps: 20_000, ..Rate::default() };
        let t0 = Instant::now();
        for i in 0..10u64 {
            r.feedback(t0 + ms(i * 100), ms(5), ms(100), tenth(5000), tenth(5000), 100, 0);
        }
        for i in 10..16u64 {
            r.feedback(t0 + ms(i * 100), ms(5 + (i - 9) * 40), ms(100), tenth(4000), tenth(5000), 100, 0);
        }
        assert!(r.kbps <= 4000, "{}", r.kbps);
    }

    #[test]
    fn a_slow_lines_sparse_loss_gets_spares() {
        // 1 in 100 lost, on a line with 3 fragments a report: spares, and they stay
        let mut r = Rate::default();
        let t0 = Instant::now();
        for i in 0..100u64 {
            let lost = u32::from(i % 33 == 32);
            r.feedback(t0 + ms(i * 100), ms(40), ms(100), 4000, 4000, 3 - lost, lost);
            if i > 40 {
                assert!(r.group() > 0, "no spares at report {i}: loss {}", r.loss);
            }
        }
        // and once nothing is lost for 5 seconds, none
        for i in 100..160u64 {
            r.feedback(t0 + ms(i * 100), ms(40), ms(100), 4000, 4000, 3, 0);
        }
        assert_eq!(r.group(), 0);
    }

    /// A line of `line` kbit/s with a router's queue: the sender busy at its aim
    /// for `n` reports from `t` (the screen waiting for it); the trip is the
    /// line's own and what waits in the queue. Returns the queue's longest
    fn through_queue(r: &mut Rate, t: Instant, n: u64, line: u32, base: Duration, q: &mut f64) -> Duration {
        let mut longest = Duration::ZERO;
        for i in 0..n {
            let sent = r.kbps;
            // (the queue in seconds: what's sent in 100 ms past what the line takes)
            *q = (*q + 0.1 * (sent as f64 - line as f64) / line as f64).max(0.0);
            let trip = base + Duration::from_secs_f64(*q);
            longest = longest.max(trip - base);
            r.held_back();
            r.feedback(t + ms(i * 100), trip, ms(100), tenth(sent.min(line)), tenth(sent), 100, 0);
        }
        longest
    }

    #[test]
    fn a_busy_screen_finds_a_fast_line_in_a_second() {
        // The home network of 1 Jan 2027: 5 ms, nothing lost, a window dragged
        let mut r = Rate::default();
        fill(&mut r, Instant::now(), 12, 100_000, |_| ms(5));
        assert!(r.kbps >= 15_000, "{}", r.kbps);
    }

    #[test]
    fn what_waits_in_quic_is_a_queue_too() {
        // A line that drops what's over 4 Mbit/s: QUIC's own speed comes down,
        // the trip stays the line's own, and what the aim sends over that
        // waits in QUIC (door.rs tells it). Not up to 40 Mbit/s with seconds of
        // it waiting: down near the line, and what waits stays short
        let mut r = Rate::default();
        let t0 = Instant::now();
        let line = 4_000u32;
        let mut waiting = 0u64;
        let mut longest = 0.0f64;
        for i in 0..200u64 {
            let sent = r.kbps;
            waiting = (waiting + tenth(sent)).saturating_sub(tenth(line));
            r.backlog = waiting;
            if i >= 100 {
                longest = longest.max(waiting as f64 * 8.0 / line as f64);
            }
            r.held_back();
            let out = tenth(sent.min(line));
            r.feedback(t0 + ms(i * 100), ms(5), ms(100), out, out, 100, 0);
        }
        assert!(r.kbps <= line * 3 / 2, "{}", r.kbps);
        assert!(r.kbps >= line / 2, "{}", r.kbps);
        assert!(longest < 800.0, "{longest} ms waiting");
    }

    #[test]
    fn a_slow_screen_that_waits_goes_up_too() {
        // 6 frames a second, each as big as the aim lets it (a fifth of it is
        // sent): some reports have none. Up, if not quickly
        let mut r = Rate::default();
        let t0 = Instant::now();
        for i in 0..50u64 {
            if (i * 100) % 167 < 100 {
                r.held_back();
            }
            r.feedback(t0 + ms(i * 100), ms(5), ms(100), tenth(r.kbps) / 5, tenth(r.kbps) / 5, 20, 0);
        }
        assert!(r.kbps >= START_KBPS * 3, "{}", r.kbps);
    }

    /// The screen of the test machine: `fps` frames a second, each as big as
    /// the aim's share of one of the encoder's 30 (x264 sizes them so), into a
    /// line of `line` kbit/s with a router's queue, for `n` reports. The trip
    /// is the line's own, what waits in the queue, and a frame's own time on
    /// the line. Returns the longest trip past the line's own
    fn screen(r: &mut Rate, t: Instant, n: u64, fps: f64, line: u32, base: Duration, q: &mut f64) -> Duration {
        let mut longest = Duration::ZERO;
        for i in 0..n {
            let sent = r.kbps as f64 * fps / 30.0;
            *q = (*q + 0.1 * (sent - line as f64) / line as f64).max(0.0);
            let frame = r.kbps as f64 / 30.0 / line as f64;   // (seconds on the line)
            let trip = base + Duration::from_secs_f64(*q + frame / 2.0);
            longest = longest.max(trip - base);
            r.held_back();
            let got = sent.min(line as f64) as u32;
            r.feedback(t + ms(i * 100), trip, ms(100), tenth(got), tenth(sent as u32), 100, 0);
        }
        longest
    }

    #[test]
    fn a_slow_line_isnt_run_over() {
        // The test machine on a 4 Mbit/s line of 20 ms, at 9 frames a second:
        // the aim stays within reach of the line, the queue short
        let mut r = Rate::default();
        let (t0, mut q) = (Instant::now(), 0.0);
        screen(&mut r, t0, 50, 9.0, 4_000, ms(20), &mut q);
        let longest = screen(&mut r, t0 + ms(5000), 250, 9.0, 4_000, ms(20), &mut q);
        assert!(longest < ms(200), "{longest:?}");
        assert!(r.kbps <= 4_000 * 30 / 9, "{}", r.kbps);
    }

    #[test]
    fn a_slow_lines_frames_make_it_smaller_not_slow() {
        // The same line: a queue only of each frame's own time takes the aim
        // down a little, not to what the screen sent
        let mut r = Rate::default();
        let (t0, mut q) = (Instant::now(), 0.0);
        screen(&mut r, t0, 50, 9.0, 4_000, ms(20), &mut q);
        let mut lowest = u32::MAX;
        for s in 0..25u64 {
            screen(&mut r, t0 + ms(5000 + s * 1000), 10, 9.0, 4_000, ms(20), &mut q);
            lowest = lowest.min(r.kbps);
        }
        assert!(lowest >= 3_500, "{lowest}");
    }

    #[test]
    fn the_home_network_at_18_frames() {
        // 100 Mbit/s on 5 ms, 18 frames a second: well up within two seconds
        let mut r = Rate::default();
        let (t0, mut q) = (Instant::now(), 0.0);
        screen(&mut r, t0, 20, 18.0, 100_000, ms(5), &mut q);
        assert!(r.kbps >= 10_000, "{}", r.kbps);
    }

    #[test]
    fn short_bursts_take_it_up_too() {
        // A window opened every 2 s: a third of a second busy, then still
        let mut r = Rate::default();
        let t0 = Instant::now();
        for b in 0..5u64 {
            let t = t0 + ms(b * 2000);
            for i in 0..4u64 {
                r.held_back();
                r.feedback(t + ms(i * 100), ms(5), ms(100), tenth(r.kbps), tenth(r.kbps), 100, 0);
            }
            for i in 4..20u64 {
                r.feedback(t + ms(i * 100), ms(5), ms(100), 300, 300, 1, 0);
            }
        }
        assert!(r.kbps >= START_KBPS * 4, "{}", r.kbps);
    }

    #[test]
    fn a_quick_start_overshoots_once_and_settles() {
        // 8 Mbit/s on 20 ms: up quickly, one queue, then near the line for good
        let mut r = Rate::default();
        let (t0, mut q) = (Instant::now(), 0.0);
        through_queue(&mut r, t0, 40, 8_000, ms(20), &mut q);
        let cut = r.last_cut.expect("a queue was seen");
        assert!(r.kbps <= 8_000, "{}", r.kbps);
        // the next 20 seconds: never a queue as long as the first, and the aim near the line
        let longest = through_queue(&mut r, t0 + ms(4000), 200, 8_000, ms(20), &mut q);
        assert!(longest < ms(400), "{longest:?}");
        assert!((5_000..=9_500).contains(&r.kbps), "{}", r.kbps);
        assert!(r.last_cut.is_none_or(|t| t == cut || t.duration_since(cut) >= Duration::from_secs(3)));
    }

    #[test]
    fn a_still_screen_doesnt_go_up_quickly() {
        // One big picture (held back once), then nothing: a step at most
        let mut r = Rate::default();
        let t0 = Instant::now();
        r.held_back();
        r.feedback(t0, ms(5), ms(100), 30_000, 30_000, 25, 0);
        for i in 1..30u64 {
            r.feedback(t0 + ms(i * 100), ms(5), ms(100), 300, 300, 1, 0);
        }
        assert!(r.kbps <= START_KBPS * 11 / 10, "{}", r.kbps);
    }
}
