//! Zirah Remote's line: see src/remote/CONTRACT.md.
pub mod app;
pub mod carry;
pub mod check;
pub mod desk;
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
pub mod sound;
pub mod tcp;
pub mod trips;
pub mod wipe;
pub mod wire;

/// Zirah Remote's own version of the line (both ends must have the same)
pub const PROTOCOL: u32 = 1;
/// The Zirah's UDP port, unless the shell says another
pub const PORT: u16 = 4741;

/// What the line asks for each UDP socket it takes, to receive and to send
/// (the relay asks the same, relay/serve.rs)
pub const UDP_BUFFER: usize = 4 << 20;

/// Room for a busy line's packets while the program waits for the processor.
/// Linux's default, 208 KiB, holds only about a hundred of them, and when the
/// line wasn't given the processor for a moment (a loaded computer, a virtual
/// machine) the kernel dropped the rest (/proc/net/snmp RcvbufErrors, 2 Jan
/// 2027): a packet lost beyond a frame's spares costs that frame, and then a
/// key frame. Linux gives at most net.core.rmem_max / wmem_max, which Zirah
/// raises to 4 MiB (/usr/lib/sysctl.d/60-zirah-remote.conf); the memory is
/// taken only while packets wait. A buffer already as big (a computer set up
/// for more) is left as it is. What the kernel gave is said once, on stderr
/// (the journal's debug level on Linux, where it counts twice what it gives)
pub fn roomy(socket: &std::net::UdpSocket) {
    let s = socket2::SockRef::from(socket);
    let has = |n: std::io::Result<usize>| n.map_or(0, |n| if cfg!(target_os = "linux") { n / 2 } else { n });
    if has(s.recv_buffer_size()) < UDP_BUFFER {
        let _ = s.set_recv_buffer_size(UDP_BUFFER);
    }
    if has(s.send_buffer_size()) < UDP_BUFFER {
        let _ = s.set_send_buffer_size(UDP_BUFFER);
    }
    static SAID: std::sync::Once = std::sync::Once::new();
    SAID.call_once(|| {
        let kib = |n: std::io::Result<usize>| n.map(|n| (n / 1024).to_string()).unwrap_or_else(|_| "?".into());
        let level = if cfg!(target_os = "linux") { "<7>" } else { "" };
        eprintln!(
            "{level}zirah-remote-line: UDP buffers {} KiB to receive, {} KiB to send (asked for {} KiB each)",
            kib(s.recv_buffer_size()),
            kib(s.send_buffer_size()),
            UDP_BUFFER / 1024
        );
    });
}

#[cfg(test)]
mod tests {
    // More room, never less than the socket had
    #[test]
    fn roomy_never_makes_a_buffer_smaller() {
        let socket = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
        let s = socket2::SockRef::from(&socket);
        let (rb, sb) = (s.recv_buffer_size().unwrap(), s.send_buffer_size().unwrap());
        super::roomy(&socket);
        assert!(s.recv_buffer_size().unwrap() >= rb);
        assert!(s.send_buffer_size().unwrap() >= sb);
    }
}
