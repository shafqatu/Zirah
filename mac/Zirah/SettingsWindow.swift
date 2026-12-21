// Zirah for Mac: Settings… (⌘,). Pages (ui/): This Mac's share (memory,
// cores, disk), Shared folders, Copy paste and keys, Display, Zirah for Mac.
import AppKit

final class SettingsController: NSWindowController, NSWindowDelegate {
    private let page = WebPage(page: "settings")
    private weak var machine: Machine?
    private var current = "share"
    /// The settings changed (Zirah is told; folders change live)
    var onChange: (() -> Void)?
    var onRestart: (() -> Void)?
    var onRemove: (() -> Void)?
    var zirahVersion: () -> String = { "" }

    init(machine: Machine) {
        self.machine = machine
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 920, height: 640),
                              styleMask: [.titled, .closable, .miniaturizable, .fullSizeContentView],
                              backing: .buffered, defer: false)
        window.title = "Zirah Settings"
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
    }
    required init?(coder: NSCoder) { fatalError() }

    func open(_ pageName: String) {
        current = pageName
        refresh()
        showWindow(nil)
        window?.makeKeyAndOrderFront(nil)
    }

    func refresh() {
        guard let machine else { return }
        let s = Settings.load()
        let diskUsed = HostInfo.allocatedBytes(Paths.disk)
        page.send([
            "page": current,
            "theme": s.look, "dark": s.lookDark,
            "settings": [
                "memoryGB": s.memoryGB, "cpus": s.cpus > 0 ? s.cpus : Machine.cpuCount, "diskGB": s.diskGB,
                "clipboard": s.clipboard, "drops": s.drops, "fullScreenKeys": s.fullScreenKeys,
                "followTimeZone": s.followTimeZone, "followDark": s.followDark, "microphone": s.microphone,
                "folders": s.folders.map { ["name": $0.name, "path": $0.path, "readOnly": $0.readOnly,
                                             "missing": !FileManager.default.fileExists(atPath: $0.path)] },
            ],
            "running": ["memoryGB": machine.runningMemoryGB, "cpus": machine.runningCPUs, "on": machine.vm != nil,
                        "microphone": machine.runningMicrophone],
            "mac": ["memory": HostInfo.memoryBytes, "cores": HostInfo.cores, "free": HostInfo.freeBytes(), "total": HostInfo.totalBytes(),
                    "fileVault": HostInfo.fileVault, "chip": HostInfo.chipName, "macOS": HostInfo.macOSVersion,
                    "used": usedMemory()],
            "disk": ["used": diskUsed, "home": (Paths.home.path as NSString).abbreviatingWithTildeInPath],
            "app": HostInfo.appVersion, "zirah": zirahVersion(),
        ])
    }

    /// What macOS and the Mac's apps use now (active, wired and compressed memory)
    private func usedMemory() -> UInt64 {
        var stats = vm_statistics64()
        var count = mach_msg_type_number_t(MemoryLayout<vm_statistics64>.size / MemoryLayout<integer_t>.size)
        let r = withUnsafeMutablePointer(to: &stats) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(count)) { host_statistics64(mach_host_self(), HOST_VM_INFO64, $0, &count) }
        }
        guard r == KERN_SUCCESS else { return 0 }
        let page = UInt64(vm_kernel_page_size)
        return (UInt64(stats.active_count) + UInt64(stats.wire_count) + UInt64(stats.compressor_page_count)) * page
    }

    private func act(_ m: [String: Any]) {
        var s = Settings.load()
        switch m["act"] as? String {
        case "page": current = m["page"] as? String ?? "share"
        case "memory": if let gb = m["gb"] as? Int, [2, 4, 6, 8, 12, 16].contains(gb), UInt64(gb) << 30 < HostInfo.memoryBytes { s.memoryGB = gb }
        case "cpus": if let n = m["n"] as? Int, n >= 1, n <= HostInfo.cores { s.cpus = n }
        case "toggle":
            guard let key = m["key"] as? String, let on = m["on"] as? Bool else { break }
            switch key {
            case "clipboard": s.clipboard = on
            case "drops": s.drops = on
            case "fullScreenKeys": s.fullScreenKeys = on
            case "followTimeZone": s.followTimeZone = on
            case "followDark": s.followDark = on
            case "microphone": s.microphone = on
            default: break
            }
        case "shareFolder":
            AppDelegate.chooseFolder(for: window) { [weak self] in self?.onChange?(); self?.refresh() }
            return
        case "unshare": if let p = m["path"] as? String { s.folders.removeAll { $0.path == p } }
        case "folderMode":
            if let p = m["path"] as? String, let ro = m["readOnly"] as? Bool, let i = s.folders.firstIndex(where: { $0.path == p }) { s.folders[i].readOnly = ro }
        case "showFolder": if let p = m["path"] as? String { NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath: p)]) }
        case "showHome": NSWorkspace.shared.activateFileViewerSelecting([Paths.disk]); return
        case "restart": onRestart?(); return
        case "remove": onRemove?(); return
        case "fileVault": NSWorkspace.shared.open(URL(string: "x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension")!); return
        case "website": NSWorkspace.shared.open(URL(string: "https://shafqatu.github.io/Zirah/")!); return
        default: return
        }
        if s != Settings.load() { s.save(); onChange?() }
        refresh()
    }
}
