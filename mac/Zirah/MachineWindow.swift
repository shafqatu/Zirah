// Zirah for Mac: the window Zirah runs in. Zirah's screen fills it and
// follows its size at the Mac's sharpness; a card (one of the app's pages)
// covers it while Zirah is paused, off or being saved. Files dropped from
// Finder are copied into Zirah's Downloads; the clipboard is shared.
import AppKit
import Virtualization

/// Holds Zirah's screen, the card and the drop catcher
final class MachineView: NSView {}

/// Takes files dropped from Finder. It lies over everything, see-through,
/// and lets every click through to Zirah's screen or the card. AppKit picks
/// a drop's view front to back among views that take drops, hidden ones
/// included, so without it the card's web view (hidden or not) took every
/// drop and Zirah never saw it.
final class DropCatcher: NSView {
    var onDrop: (([URL]) -> Bool)?
    var canDrop: (() -> Bool)?

    override init(frame: NSRect) {
        super.init(frame: frame)
        wantsLayer = true
        layer?.borderColor = NSColor.controlAccentColor.cgColor
        registerForDraggedTypes([.fileURL])
    }
    required init?(coder: NSCoder) { fatalError() }

    override func hitTest(_ point: NSPoint) -> NSView? { nil }

    private func ring(_ on: Bool) {
        layer?.borderWidth = on ? 4 : 0
        layer?.backgroundColor = on ? NSColor.controlAccentColor.withAlphaComponent(0.12).cgColor : nil
    }
    private func files(_ info: NSDraggingInfo) -> [URL] {
        info.draggingPasteboard.readObjects(forClasses: [NSURL.self], options: [.urlReadingFileURLsOnly: true]) as? [URL] ?? []
    }
    override func draggingEntered(_ info: NSDraggingInfo) -> NSDragOperation {
        guard !files(info).isEmpty, canDrop?() == true else { return [] }
        ring(true)
        return .copy
    }
    override func draggingUpdated(_ info: NSDraggingInfo) -> NSDragOperation {
        layer?.borderWidth == 0 ? [] : .copy
    }
    override func draggingExited(_ info: NSDraggingInfo?) { ring(false) }
    override func draggingEnded(_ info: NSDraggingInfo) { ring(false) }
    override func performDragOperation(_ info: NSDraggingInfo) -> Bool {
        ring(false)
        return onDrop?(files(info)) ?? false
    }
}

final class MachineWindowController: NSWindowController, NSWindowDelegate, NSToolbarDelegate {
    let machine: Machine
    let screen = VZVirtualMachineView()
    let card = WebPage(page: "card")
    private let holder = MachineView()
    private let catcher = DropCatcher()
    private let toast = NSTextField(labelWithString: "")
    /// Asks the app to quit (closing the window is Quit)
    var onClose: (() -> Void)?
    var onSettings: ((String) -> Void)?
    var onShareFolder: (() -> Void)?
    private var seenPasteboard = MachineWindowController.pasteboard.changeCount
    private(set) var desktopHere = false
    private var dropTimers: [String: DispatchWorkItem] = [:]

    init(machine: Machine) {
        self.machine = machine
        let visible = NSScreen.main?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1440, height: 900)
        let size = NSSize(width: max(1024, visible.width * 0.78), height: max(640, visible.height * 0.82))
        let window = NSWindow(contentRect: NSRect(origin: .zero, size: size),
                              // (not full-size content: the title bar would cover Zirah's top bar)
                              styleMask: [.titled, .closable, .miniaturizable, .resizable],
                              backing: .buffered, defer: false)
        window.title = "Zirah"
        window.minSize = NSSize(width: 800, height: 520)
        window.collectionBehavior = [.fullScreenPrimary]
        window.tabbingMode = .disallowed
        window.center()
        window.setFrameAutosaveName("Zirah")
        super.init(window: window)
        window.delegate = self

        holder.frame = NSRect(origin: .zero, size: size)
        holder.autoresizingMask = [.width, .height]
        window.contentView = holder
        screen.automaticallyReconfiguresDisplay = true
        screen.capturesSystemKeys = false
        screen.frame = holder.bounds
        screen.autoresizingMask = [.width, .height]
        holder.addSubview(screen)
        card.view.frame = holder.bounds
        card.view.autoresizingMask = [.width, .height]
        card.view.isHidden = true
        holder.addSubview(card.view)
        catcher.frame = holder.bounds
        catcher.autoresizingMask = [.width, .height]
        holder.addSubview(catcher)
        toast.font = .systemFont(ofSize: 13, weight: .medium)
        toast.textColor = .white
        toast.alignment = .center
        toast.wantsLayer = true
        toast.drawsBackground = true
        toast.backgroundColor = NSColor.black.withAlphaComponent(0.72)
        toast.isHidden = true
        holder.addSubview(toast)
        catcher.canDrop = { [weak self] in self?.canTakeFiles ?? false }
        catcher.onDrop = { [weak self] urls in self?.drop(urls) ?? false }

        let bar = NSToolbar(identifier: "Zirah")
        bar.delegate = self
        bar.displayMode = .iconOnly
        window.toolbar = bar
        window.toolbarStyle = .unifiedCompact
        window.titlebarSeparatorStyle = .line

        card.onAct = { [weak self] m in self?.cardAct(m) }
        NotificationCenter.default.addObserver(self, selector: #selector(becameKey), name: NSWindow.didBecomeKeyNotification, object: window)
    }
    required init?(coder: NSCoder) { fatalError() }

    // ------------------------------------------------------------ state

    func show(_ state: Machine.State) {
        screen.virtualMachine = machine.vm
        let look = lookState()
        switch state {
        case .running, .starting, .stopping:
            card.view.isHidden = true
            if state == .running { window?.makeFirstResponder(screen) }
        case .paused:
            card.view.isHidden = false
            card.send(["card": "paused"].merging(look) { a, _ in a })
        case .saving:
            card.view.isHidden = false
            card.send(["card": "saving"].merging(look) { a, _ in a })
        case .off:
            card.view.isHidden = false
            card.send(["card": "off", "fresh": machine.startedFreshAfterSave].merging(look) { a, _ in a })
        case .failed(let why):
            card.view.isHidden = false
            card.send(["card": "failed", "why": why].merging(look) { a, _ in a })
        }
        window?.toolbar?.validateVisibleItems()
        refreshPauseItem()
    }

    func lookState() -> [String: Any] {
        let s = Settings.load()
        return ["theme": s.look, "dark": s.lookDark]
    }

    private func cardAct(_ m: [String: Any]) {
        switch m["act"] as? String {
        case "resume": machine.resume()
        case "start": machine.start()
        case "settings": onSettings?(m["page"] as? String ?? "share")
        case "log": NSWorkspace.shared.activateFileViewerSelecting([Paths.consoleLog])
        default: break
        }
    }

    // ------------------------------------------------------------ what Zirah is told

    var scale: Double { Double(window?.backingScaleFactor ?? 2) }

    func windowDidChangeBackingProperties(_ n: Notification) { (NSApp.delegate as? AppDelegate)?.sendSettings() }
    func windowDidChangeScreen(_ n: Notification) { (NSApp.delegate as? AppDelegate)?.sendSettings() }

    var fullScreen: Bool { window?.styleMask.contains(.fullScreen) ?? false }

    // Full screen is Zirah and nothing else: the toolbar goes while it lasts
    // (the Mac's menu bar still comes down when the pointer is pushed to the top)
    func windowWillEnterFullScreen(_ n: Notification) { window?.toolbar?.isVisible = false }
    func windowDidFailToEnterFullScreen(_ window: NSWindow) { window.toolbar?.isVisible = true }

    func windowDidEnterFullScreen(_ n: Notification) {
        screen.capturesSystemKeys = Settings.load().fullScreenKeys
        machine.link.send(["t": "window", "fullScreen": true])
    }
    func windowDidExitFullScreen(_ n: Notification) {
        window?.toolbar?.isVisible = true
        screen.capturesSystemKeys = false
        machine.link.send(["t": "window", "fullScreen": false])
    }

    /// Dragged to another size: Zirah's screen follows (the view tells the
    /// guest the new size; Zirah's shell takes it when told the window changed)
    func windowDidEndLiveResize(_ n: Notification) {
        if !fullScreen { machine.link.send(["t": "window", "fullScreen": false]) }
    }

    func linked(_ on: Bool) {
        if !on { desktopHere = false }
        else { machine.link.send(["t": "window", "fullScreen": fullScreen]) }
    }

    func desktop(_ here: Bool) {
        desktopHere = here
        if here { seenPasteboard = -1; becameKey() }
    }

    // ------------------------------------------------------------ closing

    /// Closing the window is Quit: Zirah is saved and carries on next time
    func windowShouldClose(_ sender: NSWindow) -> Bool {
        var s = Settings.load()
        if !s.closeNoteShown, machine.state == .running || machine.state == .paused {
            let a = NSAlert()
            a.messageText = "Closing the window quits Zirah"
            a.informativeText = "Zirah is saved as it is, with your apps and windows, and carries on from there the next time you open it."
            a.addButton(withTitle: "Quit")
            a.addButton(withTitle: "Cancel")
            a.showsSuppressionButton = true
            a.suppressionButton?.title = "Don’t say this again"
            let answer = a.runModal()
            if a.suppressionButton?.state == .on { s.closeNoteShown = true; s.save() }
            if answer != .alertFirstButtonReturn { return false }
        }
        onClose?()
        return false
    }

    // ------------------------------------------------------------ toolbar

    private let foldersID = NSToolbarItem.Identifier("folders")
    private let pauseID = NSToolbarItem.Identifier("pause")
    private let pauseButton = NSButton(frame: NSRect(x: 0, y: 0, width: 36, height: 28))
    private let fullID = NSToolbarItem.Identifier("full")

    func toolbarDefaultItemIdentifiers(_ t: NSToolbar) -> [NSToolbarItem.Identifier] { [.flexibleSpace, foldersID, pauseID, fullID] }
    func toolbarAllowedItemIdentifiers(_ t: NSToolbar) -> [NSToolbarItem.Identifier] { [.flexibleSpace, foldersID, pauseID, fullID] }

    func toolbar(_ t: NSToolbar, itemForItemIdentifier id: NSToolbarItem.Identifier, willBeInsertedIntoToolbar: Bool) -> NSToolbarItem? {
        switch id {
        case foldersID:
            let item = NSMenuToolbarItem(itemIdentifier: id)
            item.image = NSImage(systemSymbolName: "folder.badge.person.crop", accessibilityDescription: "Shared folders")
                ?? NSImage(systemSymbolName: "folder", accessibilityDescription: "Shared folders")
            item.label = "Shared folders"
            item.toolTip = "Mac folders Zirah can see"
            item.showsIndicator = true
            item.menu = NSMenu()
            item.menu.delegate = self
            return item
        case pauseID:
            // Its own button: changing a toolbar item's picture once it's on the bar
            // makes AppKit raise "unrecognized selector _setActionImage:" (macOS 27)
            let item = NSToolbarItem(itemIdentifier: id)
            item.label = "Pause"
            item.view = pauseButton
            pauseButton.bezelStyle = .texturedRounded
            pauseButton.target = self
            pauseButton.action = #selector(togglePause)
            pauseButton.image = NSImage(systemSymbolName: "pause.fill", accessibilityDescription: "Pause")
            return item
        case fullID:
            let item = NSToolbarItem(itemIdentifier: id)
            item.image = NSImage(systemSymbolName: "arrow.up.left.and.arrow.down.right", accessibilityDescription: "Full screen")
            item.label = "Full screen"
            item.toolTip = "Full screen (⌃⌘F)"
            // Through this controller: NSWindow's own check of toggleFullScreen treats
            // what it checks as a menu item and raises on a toolbar item (macOS 27)
            item.target = self
            item.action = #selector(goFullScreen)
            item.isBordered = true
            return item
        default: return nil
        }
    }

    private func refreshPauseItem() {
        guard let item = window?.toolbar?.items.first(where: { $0.itemIdentifier == pauseID }) else { return }
        let paused = machine.state == .paused
        pauseButton.image = NSImage(systemSymbolName: paused ? "play.fill" : "pause.fill", accessibilityDescription: paused ? "Resume" : "Pause")
        item.label = paused ? "Resume" : "Pause"
        pauseButton.toolTip = paused ? "Resume Zirah (⌃⌘P)" : "Pause Zirah (⌃⌘P)"
        pauseButton.isEnabled = machine.state == .running || machine.state == .paused
    }

    @objc func goFullScreen() { window?.toggleFullScreen(nil) }

    @objc func togglePause() {
        if machine.state == .paused { machine.resume() } else { machine.pause() }
    }

    // ------------------------------------------------------------ clipboard

    /// The Mac's clipboard (tests name another: ZIRAH_MAC_PASTEBOARD)
    static let pasteboard: NSPasteboard = {
        if let name = ProcessInfo.processInfo.environment["ZIRAH_MAC_PASTEBOARD"], !name.isEmpty { return NSPasteboard(name: .init(name)) }
        return .general
    }()

    private static let concealed = NSPasteboard.PasteboardType("org.nspasteboard.ConcealedType")
    private static let transient = NSPasteboard.PasteboardType("org.nspasteboard.TransientType")

    /// Copied on the Mac, then Zirah's window comes to the front: Zirah gets it
    @objc func becameKey() {
        let pb = Self.pasteboard
        guard Settings.load().clipboard, machine.link.connected, desktopHere, pb.changeCount != seenPasteboard else { return }
        seenPasteboard = pb.changeCount
        let types = pb.types ?? []
        // What password managers mark secret never goes into Zirah
        if types.contains(Self.concealed) || types.contains(Self.transient) { return }
        var data: [String: String] = [:]
        if let text = pb.string(forType: .string) { data["text/plain;charset=utf-8"] = Data(text.utf8).base64EncodedString() }
        if let html = pb.data(forType: .html), html.count < 8 << 20 { data["text/html"] = html.base64EncodedString() }
        if let png = pb.data(forType: .png) ?? pb.data(forType: .tiff).flatMap({ NSBitmapImageRep(data: $0)?.representation(using: .png, properties: [:]) }),
           png.count < 16 << 20 {
            data["image/png"] = png.base64EncodedString()
        }
        if !data.isEmpty { machine.link.send(["t": "clip", "data": data]) }
    }

    /// Copied in Zirah: the Mac's clipboard has it
    func clipFromZirah(_ m: [String: Any]) {
        guard Settings.load().clipboard, let data = m["data"] as? [String: String] else { return }
        let pb = Self.pasteboard
        pb.clearContents()
        if let t = data["text/plain;charset=utf-8"] ?? data["text/plain"], let d = Data(base64Encoded: t), let s = String(data: d, encoding: .utf8) {
            pb.setString(s, forType: .string)
        }
        if let h = data["text/html"], let d = Data(base64Encoded: h) { pb.setData(d, forType: .html) }
        if let p = data["image/png"], let d = Data(base64Encoded: p) { pb.setData(d, forType: .png) }
        seenPasteboard = pb.changeCount
    }

    // ------------------------------------------------------------ drops

    private var canTakeFiles: Bool { Settings.load().drops && machine.state == .running }

    func drop(_ urls: [URL]) -> Bool {
        guard machine.link.connected, desktopHere else {
            say("Sign in to Zirah first: dropped files go into your Downloads there")
            return false
        }
        let id = UUID().uuidString
        let dir = Paths.drops.appendingPathComponent(id, isDirectory: true)
        say(urls.count == 1 ? "Copying “\(urls[0].lastPathComponent)” into Zirah…" : "Copying \(urls.count) items into Zirah…")
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            var names: [String] = []
            do {
                try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
                for url in urls {
                    // On the same disk the copy is a clone: instant, and it takes no space
                    try FileManager.default.copyItem(at: url, to: dir.appendingPathComponent(url.lastPathComponent))
                    names.append(url.lastPathComponent)
                }
            } catch {
                DispatchQueue.main.async { self?.say("Couldn’t copy that: \(error.localizedDescription)") }
            }
            DispatchQueue.main.async {
                guard let self, !names.isEmpty else { try? FileManager.default.removeItem(at: dir); return }
                self.machine.link.send(["t": "drop", "id": id, "files": names.map { ["path": "\(id)/\($0)"] }])
                // Zirah says when it has its copies; if it never does, they go after ten minutes
                let later = DispatchWorkItem { try? FileManager.default.removeItem(at: dir) }
                self.dropTimers[id] = later
                DispatchQueue.main.asyncAfter(deadline: .now() + 600, execute: later)
            }
        }
        return true
    }

    func dropped(_ m: [String: Any]) {
        guard let id = m["id"] as? String, UUID(uuidString: id) != nil else { return }
        dropTimers.removeValue(forKey: id)?.cancel()
        try? FileManager.default.removeItem(at: Paths.drops.appendingPathComponent(id, isDirectory: true))
        toast.isHidden = true
    }

    private func say(_ text: String) {
        toast.stringValue = "  \(text)  "
        toast.sizeToFit()
        let w = min(toast.frame.width + 24, holder.bounds.width - 40)
        toast.frame = NSRect(x: (holder.bounds.width - w) / 2, y: 28, width: w, height: toast.frame.height + 14)
        toast.layer?.cornerRadius = 8
        toast.isHidden = false
        let text0 = text
        DispatchQueue.main.asyncAfter(deadline: .now() + 4) { [weak self] in
            if self?.toast.stringValue == "  \(text0)  " { self?.toast.isHidden = true }
        }
    }
}

// The Shared folders menu: the folders, and Share a Folder…
extension MachineWindowController: NSMenuDelegate {
    func menuNeedsUpdate(_ menu: NSMenu) {
        menu.removeAllItems()
        let folders = Settings.load().folders
        if folders.isEmpty {
            let none = NSMenuItem(title: "No Mac folders shared", action: nil, keyEquivalent: "")
            none.isEnabled = false
            menu.addItem(none)
        }
        for f in folders {
            let item = NSMenuItem(title: f.name, action: #selector(showFolder(_:)), keyEquivalent: "")
            item.target = self
            item.representedObject = f.path
            item.image = NSImage(systemSymbolName: f.readOnly ? "lock" : "pencil", accessibilityDescription: f.readOnly ? "Read only" : "Read and change")
            item.toolTip = f.path + (f.readOnly ? " · read only" : " · read and change")
            menu.addItem(item)
        }
        menu.addItem(.separator())
        let add = NSMenuItem(title: "Share a Folder…", action: #selector(shareFolder), keyEquivalent: "")
        add.target = self
        menu.addItem(add)
        let manage = NSMenuItem(title: "Shared Folders Settings…", action: #selector(folderSettings), keyEquivalent: "")
        manage.target = self
        menu.addItem(manage)
    }
    @objc private func showFolder(_ sender: NSMenuItem) {
        if let p = sender.representedObject as? String { NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath: p)]) }
    }
    @objc private func shareFolder() { onShareFolder?() }
    @objc private func folderSettings() { onSettings?("folders") }
}
