// Zirah for Mac: the link to zirah-mac inside Zirah (src/mac/macd.h in
// Zirah's sources) over the machine's own channel (vsock), port 700.
// Zirah's service calls this app, never the other way round: this app's
// attempts to call into Zirah before anything answered there corrupted
// Zirah's memory (Apple's framework with Linux 6.12, 16 Dec 2026). The call
// must come from a port below 1024, which only root may use inside Zirah, so
// what calls is Zirah's own service. One line of JSON per message, its kind in "t".
import Foundation
import Virtualization

final class Link: NSObject, VZVirtioSocketListenerDelegate {
    static let port: UInt32 = 700

    private weak var device: VZVirtioSocketDevice?
    private let listener = VZVirtioSocketListener()
    private var connection: VZVirtioSocketConnection?
    private var reader: DispatchSourceRead?
    private var inbox = Data()
    private var stopped = true

    /// A message from Zirah (on the main queue)
    var onMessage: (([String: Any]) -> Void)?
    /// Connected (true) or lost (false)
    var onState: ((Bool) -> Void)?
    private(set) var connected = false

    /// Waits for Zirah's service to call (it starts a few seconds into Zirah's start)
    func start(_ device: VZVirtioSocketDevice) {
        self.device = device
        stopped = false
        listener.delegate = self
        device.setSocketListener(listener, forPort: Link.port)
    }

    func stop() {
        stopped = true
        device?.removeSocketListener(forPort: Link.port)
        drop()
    }

    // On the machine's queue, the main queue
    func listener(_ l: VZVirtioSocketListener, shouldAcceptNewConnection c: VZVirtioSocketConnection, from d: VZVirtioSocketDevice) -> Bool {
        guard !stopped, c.sourcePort < 1024 else { return false }
        // One call at a time: a new one (the service restarted) replaces the old
        drop()
        attach(c)
        return true
    }

    private func attach(_ c: VZVirtioSocketConnection) {
        connection = c
        let fd = c.fileDescriptor
        _ = fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK)
        let src = DispatchSource.makeReadSource(fileDescriptor: fd, queue: .main)
        src.setEventHandler { [weak self] in self?.readSome() }
        reader = src
        src.resume()
        connected = true
        onState?(true)
    }

    private func drop() {
        reader?.cancel()
        reader = nil
        connection?.close()
        connection = nil
        inbox.removeAll()
        if connected {
            connected = false
            onState?(false)
        }
    }

    private func readSome() {
        guard let fd = connection?.fileDescriptor else { return }
        var buf = [UInt8](repeating: 0, count: 65536)
        while true {
            let n = read(fd, &buf, buf.count)
            if n > 0 { inbox.append(buf, count: n); continue }
            if n < 0 && (errno == EAGAIN || errno == EINTR) { break }
            // Closed: Zirah restarted, shut down, or the machine was saved;
            // the service calls again when it can
            drop()
            return
        }
        while let nl = inbox.firstIndex(of: 0x0A) {
            let line = inbox[inbox.startIndex..<nl]
            inbox.removeSubrange(inbox.startIndex...nl)
            if let obj = try? JSONSerialization.jsonObject(with: line) as? [String: Any] { onMessage?(obj) }
        }
        if inbox.count > 64 << 20 { drop() }
    }

    func send(_ msg: [String: Any]) {
        guard let fd = connection?.fileDescriptor,
              var data = try? JSONSerialization.data(withJSONObject: msg) else { return }
        data.append(0x0A)
        // Big messages (a picture copied) are written through in one go: the
        // socket is non-blocking, so wait briefly when it's full
        data.withUnsafeBytes { (raw: UnsafeRawBufferPointer) in
            var off = 0
            var waits = 0
            while off < raw.count {
                let n = write(fd, raw.baseAddress! + off, raw.count - off)
                if n > 0 { off += n; waits = 0; continue }
                if n < 0 && (errno == EAGAIN || errno == EINTR) && waits < 2000 {
                    waits += 1
                    var p = pollfd(fd: fd, events: Int16(POLLOUT), revents: 0)
                    _ = poll(&p, 1, 5)
                    continue
                }
                return
            }
        }
    }
}
