//! What went wrong, in plain words for the page: the line's refusals, the
//! pairing's answers and the reasons a Zirah ends a connection.
use line::app::Refused;
use serde::Serialize;

#[derive(Serialize, Debug, Clone)]
pub struct Failure {
    pub code: String,
    pub message: String,
    pub detail: String,
}

impl Failure {
    pub fn new(code: &str, message: impl Into<String>, detail: impl Into<String>) -> Self {
        Self { code: code.into(), message: message.into(), detail: detail.into() }
    }
}

/// Why a connection didn't go (pairing: while the Zirah's pairing should be open)
pub fn refused(r: Refused, pairing: bool) -> Failure {
    match r {
        Refused::NoAnswer if pairing => Failure::new(
            "no-answer",
            "No Zirah answered",
            "Check the address, and that pairing is open on the Zirah: Control Panel › Remote access › Pair an app (Sharing on older Zirahs) shows six numbers for 5 minutes. Until then it doesn’t answer computers it doesn’t know.",
        ),
        Refused::NoAnswer => Failure::new(
            "no-answer",
            "The Zirah didn’t answer",
            "It may be off or asleep, Zirah Remote may be off on it (Control Panel › Remote access; Sharing on older Zirahs), or this network can’t reach it: it needs UDP port 4741, or TCP port 443 where UDP is blocked. From outside the Zirah’s own network, the router in front of the Zirah must pass one of those ports to it, or the Zirah can be reached through a relay its company runs (Control Panel › Remote access › Reach it through).",
        ),
        Refused::KeyChanged => Failure::new(
            "key-changed",
            "This isn’t the Zirah you paired with",
            "Its keys aren’t the ones kept when you paired, so someone may be in between. Nothing was sent to it. If the Zirah was set up again, forget it here and pair again.",
        ),
        Refused::NotPaired if pairing => Failure::new(
            "not-paired",
            "Pairing isn’t open on that Zirah",
            "On the Zirah, open Control Panel › Remote access › Pair an app (Sharing on older Zirahs). If it’s open already, another computer may be pairing with it right now: wait a moment and try again.",
        ),
        Refused::NotPaired => Failure::new(
            "not-paired",
            "The Zirah doesn’t know this computer any more",
            "It was forgotten on the Zirah, or not used for six months, or its knock secret is gone there or here. Forget it on the Zirah first, then forget it here and pair again.",
        ),
        Refused::OtherVersion { theirs } => Failure::new(
            "other-version",
            "The Zirah has another version of Zirah Remote",
            if theirs > 0 {
                format!("This app speaks version {}, the Zirah version {theirs}. Update the older of the two.", line::PROTOCOL)
            } else {
                "Update the older of the two: this app, or Zirah.".to_string()
            },
        ),
        Refused::LooksInside => Failure::new(
            "looks-inside",
            "Something else answered in the Zirah’s place",
            "Nothing came back over UDP, and on TCP port 443 something other than the Zirah answered: this network’s sign-in page, a network that opens sealed connections to look inside, or another device at that address, such as a router. Zirah Remote never lets its seal be opened, so it didn’t connect. If this network has a sign-in page, sign in there first. Otherwise use another network, such as your phone’s hotspot. A router in front of the Zirah must pass TCP port 443 to it.",
        ),
        Refused::BadProof => Failure::new(
            "bad-proof",
            "The Zirah’s proof didn’t check",
            "Its ML-DSA-65 signature inside the seal was wrong, so the connection was closed. Nothing was sent.",
        ),
        Refused::Failed { what } if what.contains("no-hybrid") || what.contains("handshake") => Failure::new(
            "seal",
            "The connection couldn’t be sealed",
            "Zirah Remote only connects with TLS 1.3 and the hybrid key exchange X25519MLKEM768, and the other side didn’t agree to it.",
        ),
        Refused::Failed { what } => Failure::new("failed", "Couldn’t connect", what),
    }
}

/// Why a saved Zirah wasn't reached: as refused(), but when its relay was
/// tried as well and didn't answer either, that's said instead
pub fn not_reached(r: Refused, relay: Option<&str>) -> Failure {
    match (r, relay.filter(|n| !n.is_empty())) {
        (Refused::NoAnswer, Some(name)) => Failure::new(
            "no-answer",
            "The Zirah didn’t answer",
            format!(
                "It may be off or asleep, or Zirah Remote may be off on it (Control Panel › Remote access; Sharing on older Zirahs). This network didn’t reach it directly, and its relay, {name}, didn’t answer either, or it doesn’t carry this Zirah."
            ),
        ),
        (r, _) => refused(r, false),
    }
}

/// Pairing's own answers (from the line's pair() and pair_done())
pub fn pairing(why: &str) -> Failure {
    match why {
        "six numbers" => Failure::new("numbers", "Type the six numbers the Zirah shows", String::new()),
        "numbers" | "the numbers didn't match" => Failure::new(
            "numbers",
            "Those aren’t the numbers the Zirah shows",
            "Check them and try again. After three wrong tries the Zirah stops taking them, and you open Pair an app there again for new ones.",
        ),
        "turned-away" | "not paired" => Failure::new(
            "turned-away",
            "Not paired",
            "Don’t pair was pressed on the Zirah, or nobody pressed Pair there within 30 seconds.",
        ),
        "time" => Failure::new("time", "The six numbers ran out", "They last 5 minutes. Open Pair an app on the Zirah again for new ones."),
        "tries" => Failure::new("tries", "Too many wrong tries", "Open Pair an app on the Zirah again for new numbers."),
        w if w.starts_with("the Zirah ended") || w == "ended" => {
            Failure::new("ended", "The Zirah closed the pairing", "Its pairing may have run out, or been closed there.")
        }
        other => Failure::new("pairing", "Pairing didn’t finish", other.to_string()),
    }
}

/// Why a connection ended (the Zirah's END, or the line's own)
pub fn ended(why: &str) -> (String, String) {
    let (t, d) = match why {
        "stopped" => ("Sharing was stopped on the Zirah", "Someone there pressed Stop, or Zirah Remote was turned off."),
        "off" => ("Zirah Remote was turned off on the Zirah", ""),
        "time" => ("It took too long", "Nothing happened for 5 minutes. Connect again when you’re ready."),
        "no-answer" => ("Nobody answered at the Zirah", "The person there didn’t answer the question on its screen within 30 seconds."),
        "turned-away" => ("The person at the Zirah said no", ""),
        "too-many" => ("Too many wrong passwords", "The Zirah takes no more tries for a while."),
        // The second step (CONTRACT.md "A second step")
        "too-many-codes" => ("Too many wrong numbers", "The Zirah takes no more tries for a while. Check that your phone’s clock is right."),
        "needs-second-step" => ("The Zirah asks for a second step", "Six numbers from your phone after the password. Update Zirah Remote on this computer to sign in."),
        "no-screen" => ("The Zirah couldn’t share its screen", "Nobody may be signed in there, or its screen is off."),
        "key-changed" => ("This isn’t the Zirah you paired with", "Its keys changed. Nothing was sent."),
        "not-paired" => ("The Zirah doesn’t know this computer any more", "Forget it on the Zirah first, then forget it here and pair again."),
        "app" | "bye" => ("You disconnected", ""),
        // Coming back after a drop (CONTRACT.md "Coming back")
        "kept-over" => ("The Zirah no longer keeps your session", "The line was down longer than it waits. Your apps there are as you left them: connect again."),
        "came-back" => ("This connection moved to a new line", ""),
        // (only when coming back didn't work out: it's a dropped line, come back from)
        "service-away" => ("The Zirah started its security service again", "Its line was closed for a moment. Connect again."),
        // Long days (CONTRACT.md): the owner's "End sessions after"
        "time-up" => ("The session reached the Zirah’s time limit", "Its owner ends sessions after a set time. Your apps there are as you left them: sign in again to go on."),
        "forgotten" => ("That Zirah isn’t saved here any more", ""),
        "back" => (
            "Someone at the Zirah came back",
            "They typed the password on its screen, so the connection ended.",
        ),
        "locked" => ("The Zirah stayed locked", "It couldn’t be opened for you just now. Try again in a minute."),
        "relocked" => (
            "The Zirah locked",
            "Its own screen was covered for you, so the session ends when it locks. Connect again with your password.",
        ),
        "no-cover" => (
            "The Zirah couldn’t cover its own screen",
            "Nobody was at it, so it would have covered its screen for you first. Try again in a minute.",
        ),
        w if w.starts_with("lost") => ("The line to the Zirah was lost", "The network may have dropped. Connect again."),
        _ => ("The Zirah ended the connection", ""),
    };
    (t.to_string(), d.to_string())
}

/// What the window says while it comes back by itself (CONTRACT.md "Coming
/// back"): for the Zirah's security service starting again ("service-away":
/// the Zirah let every line go for a moment and keeps the session) a calm
/// "Reconnecting…", nothing gone wrong; for a dropped line, None (the page's
/// own "Coming back…", with the time the Zirah keeps it)
pub fn away(why: &str) -> Option<(&'static str, &'static str)> {
    match why {
        "service-away" => Some((
            "Reconnecting…",
            "The Zirah is starting its security service again, so it closed its line for a moment. Your session is kept: nothing to type, this window connects again by itself.",
        )),
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn coming_back_from_a_restart_is_calm() {
        // The bar's words for the Zirah's own restart of its security service:
        // no error, no password, nothing to do
        let (title, detail) = away("service-away").expect("its own words");
        assert_eq!(title, "Reconnecting…");
        assert!(detail.contains("nothing to type") && detail.contains("by itself"));
        for alarming in ["lost", "error", "failed", "password", "wrong"] {
            assert!(!title.to_lowercase().contains(alarming) && !detail.to_lowercase().contains(alarming), "{alarming}");
        }
        // A dropped line keeps the page's own words (the time kept shown there)
        for why in ["lost", "lost: timed out", "app-gone", ""] {
            assert!(away(why).is_none(), "{why}");
        }
        // And each reason it comes back from is one it comes back from
        assert!(crate::dropped("service-away"));
    }

    #[test]
    fn every_refusal_has_words() {
        for r in [
            Refused::NoAnswer,
            Refused::KeyChanged,
            Refused::NotPaired,
            Refused::OtherVersion { theirs: 2 },
            Refused::BadProof,
            Refused::LooksInside,
            Refused::Failed { what: "x".into() },
        ] {
            for p in [false, true] {
                let f = refused(r.clone(), p);
                assert!(!f.message.is_empty() && !f.code.is_empty());
            }
        }
        assert_eq!(refused(Refused::KeyChanged, false).code, "key-changed");
        assert!(refused(Refused::KeyChanged, false).detail.contains("someone may be in between"));
        // (still in the Zirah's list, pairing again isn't taken: forgotten there first, review)
        assert!(refused(Refused::NotPaired, false).detail.contains("Forget it on the Zirah first, then forget it here and pair again"));
        assert!(ended("not-paired").1.starts_with("Forget it on the Zirah first"));
        assert_eq!(pairing("numbers").code, "numbers");
        assert_eq!(ended("too-many").0, "Too many wrong passwords");
        assert_eq!(ended("too-many-codes").0, "Too many wrong numbers");
        assert_eq!(ended("kept-over").0, "The Zirah no longer keeps your session");
        assert!(ended("lost: timed out").0.contains("lost"));
        // The covered screen (CONTRACT.md "End words")
        assert_eq!(ended("back").0, "Someone at the Zirah came back");
        assert_eq!(ended("locked").0, "The Zirah stayed locked");
        assert_eq!(ended("relocked").0, "The Zirah locked");
        assert!(!ended("no-cover").1.is_empty());
    }

    #[test]
    fn no_answer_says_the_relay() {
        let alone = refused(Refused::NoAnswer, false).detail;
        assert!(alone.contains("router in front of the Zirah") && alone.contains("Reach it through"));
        let tried = not_reached(Refused::NoAnswer, Some("relay.example.com")).detail;
        assert!(tried.contains("its relay, relay.example.com, didn’t answer") && tried.contains("doesn’t carry this Zirah"));
        assert!(!tried.contains("Reach it through"));
        assert_eq!(not_reached(Refused::NoAnswer, None).detail, alone);
        assert_eq!(not_reached(Refused::KeyChanged, Some("relay.example.com")).code, "key-changed");
    }
}
