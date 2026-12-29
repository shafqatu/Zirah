// Zirah for Mac: the first open. Three steps (the setup pages in ui/):
//   1 Download: the newest Zirah for Apple silicon, checked against its two
//     signatures (or a Zirah image already on the Mac: "Use a file you have…")
//   2 From your Mac: language, keyboard, time zone, light or dark, memory, folders
//   3 Set up: unpacked into Zirah's own disk, then Zirah starts in its window
import AppKit

final class SetupController: NSWindowController, NSWindowDelegate {
    private let page = WebPage(page: "setup")
    private var job: Fetch?
    private var state: [String: Any] = [:]
    private var release: [String: Any]?
    /// The image to unpack (downloaded, or the person's own file)
    private var image: URL?
    private var imageSigned = true
    private var downloaded = false
    /// Setup is done: Zirah's disk is ready
    var onDone: (() -> Void)?

    /// Space setup needs: the download (deleted afterwards) and Zirah's disk to start
    private var needBytes: Int64 {
        let dl = (release?["image"] as? [String: Any])?["download"] as? Int64 ?? 1_600_000_000
        let raw = (release?["image"] as? [String: Any])?["size"] as? Int64 ?? 6_000_000_000
        return (downloaded || image != nil ? 0 : dl) + raw + 2_000_000_000
    }

    init() {
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1000, height: 660),
                              styleMask: [.titled, .closable, .miniaturizable, .fullSizeContentView],
                              backing: .buffered, defer: false)
        window.title = "Zirah for Mac"
        window.titlebarAppearsTransparent = true
        window.titleVisibility = .hidden
        window.isMovableByWindowBackground = true
        window.center()
        super.init(window: window)
        window.delegate = self
        page.view.frame = window.contentView!.bounds
        page.view.autoresizingMask = [.width, .height]
        window.contentView = page.view
        page.onAct = { [weak self] m in self?.act(m) }
        start()
    }
    required init?(coder: NSCoder) { fatalError() }

    private func push(_ change: [String: Any]) {
        state.merge(change) { _, new in new }
        var full = state
        let s = Settings.load()
        full["theme"] = s.look
        // Zirah isn't there yet to say: it will be dark if the Mac is and it follows the Mac
        full["dark"] = s.followDark ? HostInfo.dark : s.lookDark
        full["mac"] = macFacts()
        page.send(full)
    }

    private func macFacts() -> [String: Any] {
        let s = Settings.load()
        var m: [String: Any] = [
            "memory": HostInfo.memoryBytes, "cores": HostInfo.cores, "free": HostInfo.freeBytes(), "total": HostInfo.totalBytes(),
            "need": needBytes, "chip": HostInfo.chipName, "macOS": HostInfo.macOSVersion,
            "language": HostInfo.language, "languageName": Locale.current.localizedString(forIdentifier: HostInfo.language) ?? HostInfo.language,
            "timeZone": HostInfo.timeZone, "city": TimeZone.current.identifier.split(separator: "/").last.map { $0.replacingOccurrences(of: "_", with: " ") } ?? "",
            "darkNow": HostInfo.dark, "fileVault": HostInfo.fileVault,
            "settings": ["memoryGB": s.memoryGB, "followTimeZone": s.followTimeZone, "followDark": s.followDark,
                         "folders": s.folders.map { ["name": $0.name, "path": $0.path, "readOnly": $0.readOnly] }],
        ]
        if let kb = HostInfo.keyboard { m["keyboard"] = kb.variant.isEmpty ? kb.layout : "\(kb.layout) (\(kb.variant))" }
        return m
    }

    private func start() {
        if !HostInfo.appleSilicon {
            push(["step": "notThisMac"])
            return
        }
        push(["step": "welcome", "release": "looking"])
        let latest = Fetch(["latest"])
        latest.onEvent = { [weak self] e in
            guard let self else { return }
            if e["type"] as? String == "release" {
                self.release = e["version"] is NSNull ? nil : e
                self.push(["release": e["version"] is NSNull ? "none" : (e["image"] is NSNull ? "noMac" : "ready"), "releaseInfo": e])
            } else if e["type"] as? String == "failed" {
                self.push(["release": "offline", "why": e["message"] ?? ""])
            }
        }
        job = latest
        latest.run()
    }

    private func act(_ m: [String: Any]) {
        switch m["act"] as? String {
        case "download": download()
        case "stop": job?.stop(); push(["step": "welcome"])
        case "useFile": chooseFile()
        case "retry": start()
        case "memory":
            if let gb = m["gb"] as? Int, [2, 4, 6, 8].contains(gb) { var s = Settings.load(); s.memoryGB = gb; s.save(); push([:]) }
        case "toggle":
            if let key = m["key"] as? String, let on = m["on"] as? Bool {
                var s = Settings.load()
                if key == "followTimeZone" { s.followTimeZone = on }
                if key == "followDark" { s.followDark = on }
                s.save()
                push([:])
            }
        case "look":
            if let name = m["name"] as? String { var s = Settings.load(); s.look = name; s.save(); push([:]) }
        case "shareFolder":
            AppDelegate.chooseFolder(for: window) { [weak self] in self?.push([:]) }
        case "unshare":
            if let path = m["path"] as? String { var s = Settings.load(); s.folders.removeAll { $0.path == path }; s.save(); push([:]) }
        case "setUp": setUp()
        case "storage": NSWorkspace.shared.open(URL(string: "x-apple.systempreferences:com.apple.settings.Storage")!)
        case "back": push(["step": "welcome"])
        case "website": NSWorkspace.shared.open(URL(string: "https://shafqatu.github.io/Zirah/download.html")!)
        case "quit": quitApp()
        default: break
        }
    }

    // ------------------------------------------------------------ 1 download

    private func download() {
        if HostInfo.freeBytes() < needBytes { push(["step": "noSpace"]); return }
        push(["step": "downloading", "stage": "list", "done": 0, "total": 0, "rate": 0, "from": "", "fromWhy": ""])
        let dl = Fetch(["download", Paths.download.path])
        dl.onEvent = { [weak self] e in
            guard let self else { return }
            switch e["type"] as? String {
            case "stage": self.push(["stage": e["stage"] ?? ""])
            case "progress": self.push(["done": e["done"] ?? 0, "total": e["total"] ?? 0, "rate": e["rate"] ?? 0])
            case "release": self.push(["name": e["name"] ?? "Zirah"])
            // Where the download comes from: GitHub, or SourceForge when GitHub doesn't answer
            case "source": self.push(["from": e["words"] ?? "", "fromWhy": e["why"] ?? ""])
            case "done":
                if let p = e["path"] as? String {
                    self.image = URL(fileURLWithPath: p)
                    self.imageSigned = true
                    self.downloaded = true
                    self.push(["step": "fromMac", "signed": true])
                }
            case "failed": self.push(["step": "failed", "why": e["message"] ?? "", "detail": e["detail"] ?? "", "code": e["code"] ?? ""])
            default: break
            }
        }
        job = dl
        dl.run()
    }

    /// "Use a file you have…": a Zirah image for arm64 (.iso, .raw, or packed .zst/.xz)
    private func chooseFile() {
        let panel = NSOpenPanel()
        panel.message = "Choose a Zirah image for Apple silicon (arm64): an .iso, a .raw file, or a packed .raw.zst"
        panel.prompt = "Use This File"
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        panel.beginSheetModal(for: window!) { [weak self] r in
            guard r == .OK, let url = panel.url, let self else { return }
            self.push(["step": "checkingFile", "file": url.lastPathComponent])
            let look = Fetch(["inspect", url.path])
            look.onEvent = { e in
                if e["type"] as? String == "image" {
                    if e["usable"] as? Bool == true {
                        self.image = url
                        self.imageSigned = e["signed"] as? Bool ?? false
                        self.downloaded = false
                        self.push(["step": "fromMac", "signed": self.imageSigned, "file": url.lastPathComponent])
                    } else {
                        let arch = e["arch"] as? String ?? ""
                        let why = e["zirah"] as? Bool != true ? "This file isn’t a Zirah image."
                            : arch != "arm64" ? "This Zirah is for Intel and AMD computers. Zirah for Mac needs the one for Apple silicon (arm64)."
                            : "Some of this image’s parts are missing."
                        self.push(["step": "failed", "why": why, "detail": url.path, "code": "image"])
                    }
                } else if e["type"] as? String == "failed" {
                    self.push(["step": "failed", "why": e["message"] ?? "", "detail": e["detail"] ?? "", "code": e["code"] ?? ""])
                }
            }
            self.job = look
            look.run()
        }
    }

    // ------------------------------------------------------------ 3 set up

    private func setUp() {
        guard let image else { return }
        if HostInfo.freeBytes() < needBytes { push(["step": "noSpace"]); return }
        Paths.ensure()
        // The first start's card wears the look Zirah will have, until Zirah says
        var s = Settings.load()
        if s.followDark { s.lookDark = HostInfo.dark; s.save() }
        push(["step": "settingUp", "stage": "checking", "done": 0, "total": 0])
        let unpack = Fetch(["unpack", image.path, Paths.disk.path, String(Settings.load().diskGB)])
        unpack.onEvent = { [weak self] e in
            guard let self else { return }
            switch e["type"] as? String {
            case "stage": self.push(["stage": e["stage"] ?? ""])
            case "progress": self.push(["stage": e["stage"] ?? "", "done": e["done"] ?? 0, "total": e["total"] ?? 0])
            case "done":
                // The download isn't needed any more (a file of the person's own stays)
                if self.downloaded { try? FileManager.default.removeItem(at: Paths.download) }
                self.push(["stage": "starting"])
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.6) { self.onDone?() }
            case "failed": self.push(["step": "failed", "why": e["message"] ?? "", "detail": e["detail"] ?? "", "code": e["code"] ?? ""])
            default: break
            }
        }
        job = unpack
        unpack.run()
    }

    /// Uninstall: a download or an unpacking ends at once
    func end() { job?.end() }

    func windowWillClose(_ n: Notification) {
        job?.stop()
        if !FileManager.default.fileExists(atPath: Paths.disk.path) { quitApp() }
    }
}
