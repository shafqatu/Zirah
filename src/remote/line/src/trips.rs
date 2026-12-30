//! What the acks show, for the speed control (rate.rs): how long a packet took
//! and how much got there.
//!
//! The trip: QUIC's round trip (`Connection::rtt`) is smoothed, each new
//! measure moving it an eighth of the way. On a line that carries little (a
//! still screen, typing) a measure comes once a second or so, and a Wi-Fi bump
//! of 0.2 s then stayed in it for seconds, which the speed control took as a
//! queue and slowed for (31 Dec 2026: 2500 → 1174 kbit/s on a still screen,
//! 3789 → 902 while typing).
//!
//! What got there: the app's FEEDBACK counts only datagrams, and a tiles
//! stream could be counted only once all of it was acked, so what got through
//! came in late lumps: on 1 Mbit/s, 149 kbit/s seemed to while the line was
//! full, and a cut took the speed to the lowest (31 Dec 2026). Here it's what
//! QUIC had acked, frames, tiles and all, as the acks come.
//!
//! So the Zirah's side uses quinn's own congestion control (Cubic) inside one
//! that also counts the bytes sent and acked, and notes the shortest trip of
//! a packet acked (sent to acked) in each 10 ms, for the last 3 seconds. At
//! each of the app's reports the door takes the trip since the report before
//! and what the counts grew by (counts, not steps of time: a step that began
//! before a report would leave out what came after it). A trip taken
//! this way includes the time the app held its ack back (up to 25 ms for a
//! packet that comes alone), which QUIC's own leaves out: the door takes the
//! shorter of the two.
use quinn::congestion::{Controller, ControllerFactory, CubicConfig};
use std::any::Any;
use std::collections::VecDeque;
use std::sync::Arc;
use std::time::{Duration, Instant};

/// Since a moment: the shortest trip of a packet acked (None: none was), and
/// all the bytes acked and sent on the connection so far
#[derive(Debug, Default, PartialEq)]
pub struct Seen {
    pub shortest: Option<Duration>,
    pub acked: u64,
    pub sent: u64,
}

/// The shortest trip in each 10 ms, the last 3 seconds of them, and the bytes
/// acked and sent
#[derive(Clone, Default)]
pub struct TripLog {
    steps: VecDeque<(Instant, Duration)>,
    acked: u64,
    sent: u64,
}

impl TripLog {
    const STEP: Duration = Duration::from_millis(10);
    const KEPT: Duration = Duration::from_secs(3);

    pub fn acked(&mut self, now: Instant, trip: Duration, bytes: u64) {
        self.acked += bytes;
        match self.steps.back_mut() {
            Some((at, t)) if now.saturating_duration_since(*at) < Self::STEP => *t = (*t).min(trip),
            _ => {
                self.steps.push_back((now, trip));
                while self.steps.front().is_some_and(|(at, _)| now.saturating_duration_since(*at) > Self::KEPT) {
                    self.steps.pop_front();
                }
            }
        }
    }

    pub fn sent(&mut self, bytes: u64) {
        self.sent += bytes;
    }

    /// The shortest trip after `since` (to the nearest 10 ms), and the counts
    pub fn since(&self, since: Instant) -> Seen {
        Seen {
            shortest: self.steps.iter().filter(|(at, _)| *at > since).map(|(_, t)| *t).min(),
            acked: self.acked,
            sent: self.sent,
        }
    }
}

struct Trips {
    inner: Box<dyn Controller>,
    log: TripLog,
}

impl Controller for Trips {
    fn on_sent(&mut self, now: Instant, bytes: u64, last_packet_number: u64) {
        self.log.sent(bytes);
        self.inner.on_sent(now, bytes, last_packet_number)
    }
    fn on_ack(&mut self, now: Instant, sent: Instant, bytes: u64, app_limited: bool, rtt: &quinn_proto::RttEstimator) {
        self.log.acked(now, now.saturating_duration_since(sent), bytes);
        self.inner.on_ack(now, sent, bytes, app_limited, rtt)
    }
    fn on_end_acks(&mut self, now: Instant, in_flight: u64, app_limited: bool, largest_packet_num_acked: Option<u64>) {
        self.inner.on_end_acks(now, in_flight, app_limited, largest_packet_num_acked)
    }
    fn on_congestion_event(&mut self, now: Instant, sent: Instant, is_persistent_congestion: bool, lost_bytes: u64) {
        self.inner.on_congestion_event(now, sent, is_persistent_congestion, lost_bytes)
    }
    fn on_mtu_update(&mut self, new_mtu: u16) {
        self.inner.on_mtu_update(new_mtu)
    }
    fn window(&self) -> u64 {
        self.inner.window()
    }
    fn clone_box(&self) -> Box<dyn Controller> {
        Box::new(Trips { inner: self.inner.clone_box(), log: self.log.clone() })
    }
    fn initial_window(&self) -> u64 {
        self.inner.initial_window()
    }
    fn into_any(self: Box<Self>) -> Box<dyn Any> {
        self
    }
}

struct Factory(Arc<CubicConfig>);

impl ControllerFactory for Factory {
    fn build(self: Arc<Self>, now: Instant, current_mtu: u16) -> Box<dyn Controller> {
        Box::new(Trips { inner: self.0.clone().build(now, current_mtu), log: TripLog::default() })
    }
}

/// For the Zirah's transport config
pub fn factory() -> Arc<dyn ControllerFactory + Send + Sync + 'static> {
    Arc::new(Factory(Arc::new(CubicConfig::default())))
}

/// For the speed control, since `since`: the trip (the shortest acked, never
/// more than QUIC's own round trip; QUIC's when nothing was acked), and the
/// bytes acked and sent so far. None when the connection's control isn't
/// this one
pub fn since(conn: &quinn::Connection, since: Instant) -> Option<(Duration, Seen)> {
    let smoothed = conn.rtt();
    let t = conn.congestion_state().into_any().downcast::<Trips>().ok()?;
    let seen = t.log.since(since);
    Some((seen.shortest.map_or(smoothed, |s| s.min(smoothed)), seen))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn ms(n: u64) -> Duration {
        Duration::from_millis(n)
    }

    #[test]
    fn each_step_and_the_last_three_seconds() {
        let t0 = Instant::now();
        let mut log = TripLog::default();
        log.sent(1200);
        log.acked(t0, ms(40), 1200);
        log.acked(t0 + ms(3), ms(12), 1000);   // the same 10 ms: the shorter trip
        log.sent(500);
        log.acked(t0 + ms(30), ms(70), 300);
        assert_eq!(log.steps.len(), 2);
        assert_eq!(log.since(t0 - ms(1)), Seen { shortest: Some(ms(12)), acked: 2500, sent: 1700 });
        assert_eq!(log.since(t0 + ms(10)).shortest, Some(ms(70)));
        // nothing acked after: no trip (the door then takes QUIC's); the counts as they are
        assert_eq!(log.since(t0 + ms(30)), Seen { shortest: None, acked: 2500, sent: 1700 });
        // over 3 seconds old: gone (the counts stay)
        log.acked(t0 + ms(3200), ms(9), 100);
        assert_eq!(log.steps.len(), 1);
        assert_eq!(log.since(t0 - ms(1)), Seen { shortest: Some(ms(9)), acked: 2600, sent: 1700 });
    }

    #[test]
    fn a_bump_shows_only_while_it_lasts() {
        // acks every 20 ms and a report every 100 ms, as the door asks: 10 ms,
        // then 80 ms for 0.2 s, then 10 ms again
        let t0 = Instant::now();
        let mut log = TripLog::default();
        let mut seen = Vec::new();
        let (mut last, mut acked) = (t0 - ms(1), 0);
        for i in 0..40u64 {
            let at = t0 + ms(i * 20);
            log.acked(at, if (10..20).contains(&i) { ms(80) } else { ms(10) }, 1200);
            if i % 5 == 4 {
                let s = log.since(last);
                assert_eq!(s.acked - acked, 5 * 1200);
                seen.push(s.shortest.unwrap());
                (last, acked) = (at, s.acked);
            }
        }
        assert_eq!(seen, vec![ms(10), ms(10), ms(80), ms(80), ms(10), ms(10), ms(10), ms(10)]);
    }
}
