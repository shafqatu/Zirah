// Zirah for Mac: runs zirah-mac-fetch (mac/fetch, on USB Maker's engine),
// which downloads Zirah, checks it against Zirah's two signatures and
// unpacks it into the machine's disk. It prints one JSON object per line.
import Foundation

final class Fetch {
    private let process = Process()
    private let input = Pipe()
    private var buffer = Data()
    private var finished = false
    /// Each line it prints (main queue)
    var onEvent: (([String: Any]) -> Void)?
    /// When it ends: its exit code (main queue)
    var onEnd: ((Int32) -> Void)?

    static var tool: URL {
        Bundle.main.bundleURL.appendingPathComponent("Contents/Helpers/zirah-mac-fetch")
    }

    init(_ args: [String]) {
        process.executableURL = Fetch.tool
        process.arguments = args
        process.standardInput = input
        let out = Pipe()
        process.standardOutput = out
        process.standardError = FileHandle.nullDevice
        out.fileHandleForReading.readabilityHandler = { [weak self] h in
            let chunk = h.availableData
            DispatchQueue.main.async { self?.take(chunk) }
        }
        process.terminationHandler = { [weak self] p in
            DispatchQueue.main.async {
                guard let self, !self.finished else { return }
                self.finished = true
                out.fileHandleForReading.readabilityHandler = nil
                self.take(out.fileHandleForReading.readDataToEndOfFile())
                self.onEnd?(p.terminationStatus)
            }
        }
    }

    func run() {
        do { try process.run() } catch {
            onEvent?(["type": "failed", "message": "Zirah for Mac’s helper is missing. Download Zirah for Mac again.", "detail": error.localizedDescription])
            onEnd?(127)
        }
    }

    /// Stops the job: a download carries on later from where it was
    func stop() {
        try? input.fileHandleForWriting.close()
        let p = process
        DispatchQueue.main.asyncAfter(deadline: .now() + 3) { if p.isRunning { p.terminate() } }
    }

    /// Ends the helper now and waits until it's gone (Uninstall: nothing may
    /// write into Zirah's folder after it's deleted)
    func end() {
        finished = true
        try? input.fileHandleForWriting.close()
        if process.isRunning { process.terminate(); process.waitUntilExit() }
    }

    private func take(_ chunk: Data) {
        guard !chunk.isEmpty else { return }
        buffer.append(chunk)
        while let nl = buffer.firstIndex(of: 0x0A) {
            let line = buffer[buffer.startIndex..<nl]
            buffer.removeSubrange(buffer.startIndex...nl)
            if let o = try? JSONSerialization.jsonObject(with: line) as? [String: Any] { onEvent?(o) }
        }
    }
}
