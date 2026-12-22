// Zirah for Mac: the app. The first open sets Zirah up (Setup.swift);
// after that it opens Zirah's window, carrying on from where Quit left it.
// ⌘ shortcuts go to Zirah while its window is in front, so this app's own
// keep out of their way: Quit is ⌥⌘Q, Pause ⌃⌘P, Full screen ⌃⌘F.
import AppKit
import Virtualization

/// Quits as Quit in the menu does, from the run loop: quitting waits for the
/// machine's save, whose answer comes on the main queue, so it must never
/// start inside a main-queue block (a signal, a machine callback)
func quitApp() {
    RunLoop.main.perform(inModes: [.default, .modalPanel]) { NSApp.terminate(nil) }
}

final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuItemValidation {
    let machine = Machine()
    private var setup: SetupController?
    private var main: MachineWindowController?
    private var settingsWindow: SettingsController?
    private var zirahVersion = ""
    private var appearanceWatch: NSKeyValueObservation?
    private var quitting = false

    private let quitSignal = DispatchSource.makeSignalSource(signal: SIGUSR1, queue: .main)
    private let testSignal = DispatchSource.makeSignalSource(signal: SIGUSR2, queue: .main)

    func applicationDidFinishLaunching(_ n: Notification) {
        Paths.ensure()
        buildMenus()
        if FileManager.default.fileExists(atPath: Paths.disk.path) {
            openMachine()
        } else {
            let s = SetupController()
            s.onDone = { [weak self] in
                self?.setup?.window?.orderOut(nil)
                self?.openMachine()
                self?.setup = nil
            }
            setup = s
            s.showWindow(nil)
        }
        NSApp.activate(ignoringOtherApps: true)

        // What Zirah follows: the Mac's time zone, light or dark; the clock after sleep
        NotificationCenter.default.addObserver(forName: .NSSystemTimeZoneDidChange, object: nil, queue: .main) { [weak self] _ in self?.sendSettings() }
        NSWorkspace.shared.notificationCenter.addObserver(forName: NSWorkspace.didWakeNotification, object: nil, queue: .main) { [weak self] _ in self?.sendTime() }
        appearanceWatch = NSApp.observe(\.effectiveAppearance) { [weak self] _, _ in DispatchQueue.main.async { self?.sendSettings() } }

        // For tests: SIGUSR1 quits as Quit in the menu does (saving the machine);
        // SIGUSR2 does what test-action.json in this app's folder says, as if
        // the window came to the front ({"clip": true}) or files were dropped
        // on it ({"drop": ["/path", …]})
        signal(SIGUSR1, SIG_IGN)
        quitSignal.setEventHandler { quitApp() }
        quitSignal.resume()
        signal(SIGUSR2, SIG_IGN)
        testSignal.setEventHandler { [weak self] in
            guard let data = try? Data(contentsOf: Paths.home.appendingPathComponent("test-action.json")),
                  let act = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return }
            if act["clip"] as? Bool == true { self?.main?.becameKey() }
            if let paths = act["drop"] as? [String] { _ = self?.main?.drop(paths.map { URL(fileURLWithPath: $0) }) }
        }
        testSignal.resume()
    }

    // ------------------------------------------------------------ the machine

    private func openMachine() {
        let w = MachineWindowController(machine: machine)
        w.onClose = { quitApp() }
        w.onSettings = { [weak self] page in self?.openSettings(page) }
        w.onShareFolder = { [weak self] in self?.shareFolder(nil) }
        main = w
        machine.onState = { [weak self] st in
            self?.main?.show(st)
            self?.settingsWindow?.refresh()
            if st == .running { self?.sendTime() }
        }
        machine.link.onState = { [weak self] on in
            self?.main?.linked(on)
            if on { self?.sendSettings(hello: true); self?.sendTime() }
        }
        machine.link.onMessage = { [weak self] m in self?.fromZirah(m) }
        w.showWindow(nil)
        machine.start()
        w.show(machine.state)
    }

    private func fromZirah(_ m: [String: Any]) {
        switch m["t"] as? String {
        case "hello":
            machine.guestStarted()
            zirahVersion = m["zirah"] as? String ?? ""
            main?.desktop(m["desktop"] as? Bool ?? false)
            settingsWindow?.refresh()
        case "desktop": main?.desktop(m["here"] as? Bool ?? false)
        case "clip": main?.clipFromZirah(m)
        case "pause": machine.pause()
        case "leaveFullScreen": if main?.fullScreen == true { main?.window?.toggleFullScreen(nil) }
        case "look":
            // Zirah's look: this app's pages wear it too
            var s = Settings.load()
            if let name = m["name"] as? String, ["Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"].contains(name) { s.look = name }
            if let dark = m["dark"] as? Bool { s.lookDark = dark }
            if s != Settings.load() { s.save(); settingsWindow?.refresh() }
        case "dropped": main?.dropped(m)
        case "synced": machine.synced()
        case "stopping": machine.restartPending = m["restart"] as? Bool ?? false
        default: break
        }
    }

    /// What Zirah is told about the Mac (zirah-mac keeps it in /run/zirah-mac/host.json)
    func sendSettings(hello: Bool = false) {
        guard machine.link.connected else { return }
        let s = Settings.load()
        var m: [String: Any] = [
            "t": hello ? "hello" : "settings",
            "scale": main?.scale ?? 2,
            "timeZone": HostInfo.timeZone, "language": HostInfo.language, "region": HostInfo.region,
            "dark": HostInfo.dark, "followTimeZone": s.followTimeZone, "followDark": s.followDark,
            "fileVault": HostInfo.fileVault, "clipboard": s.clipboard, "drops": s.drops, "fullScreenKeys": s.fullScreenKeys,
            "memoryGB": machine.runningMemoryGB, "app": HostInfo.appVersion, "look": s.look,
            "folders": s.folders.filter { FileManager.default.fileExists(atPath: $0.path) }.map { ["name": $0.name, "readOnly": $0.readOnly] },
        ]
        if let kb = HostInfo.keyboard { m["keyboard"] = ["layout": kb.layout, "variant": kb.variant] }
        machine.link.send(m)
    }

    /// After the Mac slept, or Zirah was paused or carried on from Quit, its clock is behind
    func sendTime() {
        machine.link.send(["t": "time", "ms": Date().timeIntervalSince1970 * 1000])
    }

    private func settingsChanged() {
        machine.updateFolders(Settings.load().folders)
        sendSettings()
        if main?.fullScreen == true { main?.screen.capturesSystemKeys = Settings.load().fullScreenKeys }
    }

    // ------------------------------------------------------------ Settings

    private func openSettings(_ page: String) {
        if settingsWindow == nil {
            let s = SettingsController(machine: machine)
            s.onChange = { [weak self] in self?.settingsChanged() }
            s.onRestart = { [weak self] in self?.restart(nil) }
            s.onRemove = { [weak self] in self?.removeZirah() }
            s.zirahVersion = { [weak self] in self?.zirahVersion ?? "" }
            settingsWindow = s
        }
        settingsWindow?.open(page)
    }

    @objc func showSettings(_ sender: Any?) {
        guard main != nil else { return }
        openSettings("share")
    }

    /// Share a Folder…: Zirah sees it in Files, under Mac (read only to start)
    static func chooseFolder(for window: NSWindow?, done: @escaping () -> Void) {
        let panel = NSOpenPanel()
        panel.message = "Zirah will see this folder in Files, under Mac. It can only read it until you choose Read and change."
        panel.prompt = "Share"
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.allowsMultipleSelection = true
        let handle: (NSApplication.ModalResponse) -> Void = { r in
            guard r == .OK else { return }
            var s = Settings.load()
            for url in panel.urls where !s.folders.contains(where: { $0.path == url.path }) {
                // Never the whole Mac, nor its system folders
                if ["/", "/System", "/Library", "/usr", "/private", "/Applications"].contains(url.path) { continue }
                s.folders.append(SharedFolder(path: url.path, readOnly: true, name: s.nameFor(url)))
            }
            s.save()
            done()
        }
        if let window { panel.beginSheetModal(for: window, completionHandler: handle) } else { handle(panel.runModal()) }
    }

    @objc func shareFolder(_ sender: Any?) {
        AppDelegate.chooseFolder(for: main?.window) { [weak self] in
            self?.settingsChanged()
            self?.settingsWindow?.refresh()
        }
    }

    // ------------------------------------------------------------ power

    @objc func togglePause(_ sender: Any?) { main?.togglePause() }

    @objc func startZirah(_ sender: Any?) { machine.start() }

    @objc func restart(_ sender: Any?) {
        guard machine.vm != nil else { machine.start(); return }
        if ask("Restart Zirah?", "Zirah closes its apps and starts again, as from its own power menu.", "Restart") { machine.shutDown(restart: true) }
    }

    @objc func shutDown(_ sender: Any?) {
        if ask("Shut down Zirah?", "Zirah closes its apps and turns off. Next time it starts from the beginning instead of carrying on.", "Shut Down") {
            machine.shutDown()
        }
    }

    @objc func turnOff(_ sender: Any?) {
        if ask("Turn off Zirah now?", "Like pulling the plug: whatever isn’t saved in Zirah is lost. Use it only when Zirah doesn’t answer.", "Turn Off", danger: true) {
            machine.turnOff()
        }
    }

    private func ask(_ title: String, _ text: String, _ button: String, danger: Bool = false) -> Bool {
        let a = NSAlert()
        a.messageText = title
        a.informativeText = text
        a.addButton(withTitle: button)
        a.addButton(withTitle: "Cancel")
        if danger { a.alertStyle = .critical; a.buttons.first?.hasDestructiveAction = true }
        return a.runModal() == .alertFirstButtonReturn
    }

    /// Uninstall Zirah…: Zirah's disk, everything this app keeps on the Mac and
    /// the app itself are deleted for good, not put in the Bin, so nothing of
    /// Zirah is left behind (Uninstall in Store.swift)
    private func removeZirah() {
        let size = ByteCountFormatter.string(fromByteCount: HostInfo.allocatedBytes(Paths.disk), countStyle: .file)
        guard ask("Uninstall Zirah from this Mac?",
                  "Zirah’s disk (\(size)) with everything that’s only in Zirah, this app’s settings and the app itself are deleted for good. They don’t go to the Bin and can’t be brought back. Files in shared Mac folders stay.",
                  "Uninstall", danger: true) else { return }
        let uninstall = {
            self.quitting = true
            self.setup?.end()
            let left = Uninstall.everything()
            if !left.isEmpty {
                let a = NSAlert()
                a.messageText = "Zirah is uninstalled, but these couldn’t be deleted"
                a.informativeText = left.map { $0.hasSuffix(".app") ? "Zirah itself: drag it to the Bin" : $0 }.joined(separator: "\n")
                a.addButton(withTitle: "OK")
                a.runModal()
            }
            // Straight out: a normal quit, or even exit()'s own clean-up (which
            // flushes preferences), would write this app's files again
            _exit(0)
        }
        if machine.vm != nil {
            machine.onStopped = uninstall
            machine.turnOff()
        } else {
            uninstall()
        }
    }

    // ------------------------------------------------------------ quit

    /// Quit saves Zirah as it is; the next open carries on from there
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        if quitting || machine.vm == nil { return .terminateNow }
        if machine.state == .saving { return .terminateCancel }
        if machine.state == .stopping {
            // Zirah is already shutting down: quit when it's off (pulled after 30 s)
            let before = machine.onStopped
            machine.onStopped = { [weak self] in before?(); self?.quitting = true; NSApp.reply(toApplicationShouldTerminate: true) }
            DispatchQueue.main.asyncAfter(deadline: .now() + 30) { [weak self] in
                guard let self, !self.quitting else { return }
                if self.machine.state == .stopping { self.machine.turnOff(); return }
                // It was a restart, and Zirah is back up: saved as on any quit
                self.machine.onStopped = before
                self.machine.saveForQuit { saved in self.quitting = true; NSApp.reply(toApplicationShouldTerminate: true); _ = saved }
            }
            return .terminateLater
        }
        machine.saveForQuit { [weak self] saved in
            guard let self else { NSApp.reply(toApplicationShouldTerminate: true); return }
            if saved { self.quitting = true; NSApp.reply(toApplicationShouldTerminate: true); return }
            // Couldn't be saved: shut down instead, or stay
            let a = NSAlert()
            a.messageText = "Zirah couldn’t be saved"
            a.informativeText = "Shut it down instead? Your apps in Zirah close first, as when you shut down from Zirah."
            a.addButton(withTitle: "Shut Down and Quit")
            a.addButton(withTitle: "Cancel")
            if a.runModal() == .alertFirstButtonReturn {
                self.machine.resume()
                self.machine.onStopped = { self.quitting = true; NSApp.reply(toApplicationShouldTerminate: true) }
                self.machine.shutDown()
            } else {
                self.machine.resume()
                NSApp.reply(toApplicationShouldTerminate: false)
            }
        }
        return .terminateLater
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { false }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows: Bool) -> Bool {
        if !hasVisibleWindows { (main ?? setup)?.showWindow(nil) }
        return true
    }

    // ------------------------------------------------------------ menus

    private func item(_ title: String, _ action: Selector?, _ key: String = "", _ mods: NSEvent.ModifierFlags = [.command]) -> NSMenuItem {
        let i = NSMenuItem(title: title, action: action, keyEquivalent: key)
        i.keyEquivalentModifierMask = mods
        return i
    }

    private func buildMenus() {
        let bar = NSMenu()
        let appMenu = NSMenu(title: "Zirah")
        appMenu.addItem(item("About Zirah", #selector(NSApplication.orderFrontStandardAboutPanel(_:))))
        appMenu.addItem(.separator())
        appMenu.addItem(item("Settings…", #selector(showSettings(_:)), ","))
        appMenu.addItem(.separator())
        let services = NSMenu(title: "Services")
        let servicesItem = item("Services", nil)
        servicesItem.submenu = services
        NSApp.servicesMenu = services
        appMenu.addItem(servicesItem)
        appMenu.addItem(.separator())
        appMenu.addItem(item("Hide Zirah", #selector(NSApplication.hide(_:)), "h"))
        appMenu.addItem(item("Hide Others", #selector(NSApplication.hideOtherApplications(_:)), "h", [.command, .option]))
        appMenu.addItem(item("Show All", #selector(NSApplication.unhideAllApplications(_:))))
        appMenu.addItem(.separator())
        // ⌘Q is Zirah's (it closes the Zirah app in front)
        appMenu.addItem(item("Quit Zirah", #selector(NSApplication.terminate(_:)), "q", [.command, .option]))

        let machineMenu = NSMenu(title: "Machine")
        machineMenu.addItem(item("Pause", #selector(togglePause(_:)), "p", [.command, .control]))
        machineMenu.addItem(item("Start Zirah", #selector(startZirah(_:))))
        machineMenu.addItem(.separator())
        machineMenu.addItem(item("Restart…", #selector(restart(_:))))
        machineMenu.addItem(item("Shut Down…", #selector(shutDown(_:))))
        machineMenu.addItem(item("Turn Off Now…", #selector(turnOff(_:))))
        machineMenu.addItem(.separator())
        machineMenu.addItem(item("Share a Folder…", #selector(shareFolder(_:))))

        let viewMenu = NSMenu(title: "View")
        viewMenu.addItem(item("Enter Full Screen", #selector(NSWindow.toggleFullScreen(_:)), "f", [.command, .control]))

        let windowMenu = NSMenu(title: "Window")
        windowMenu.addItem(item("Minimize", #selector(NSWindow.performMiniaturize(_:)), "m"))
        windowMenu.addItem(item("Zoom", #selector(NSWindow.performZoom(_:))))
        windowMenu.addItem(.separator())
        windowMenu.addItem(item("Bring All to Front", #selector(NSApplication.arrangeInFront(_:))))
        NSApp.windowsMenu = windowMenu

        let helpMenu = NSMenu(title: "Help")
        helpMenu.addItem(item("Zirah for Mac Help", #selector(openHelp(_:))))
        helpMenu.addItem(item("Show Start-up Log", #selector(showLog(_:))))
        NSApp.helpMenu = helpMenu

        for (title, menu) in [("Zirah", appMenu), ("Machine", machineMenu), ("View", viewMenu), ("Window", windowMenu), ("Help", helpMenu)] {
            let top = NSMenuItem(title: title, action: nil, keyEquivalent: "")
            top.submenu = menu
            bar.addItem(top)
        }
        NSApp.mainMenu = bar
    }

    @objc func openHelp(_ sender: Any?) { NSWorkspace.shared.open(URL(string: "https://shafqatu.github.io/Zirah/")!) }
    @objc func showLog(_ sender: Any?) { NSWorkspace.shared.activateFileViewerSelecting([Paths.consoleLog]) }

    func validateMenuItem(_ m: NSMenuItem) -> Bool {
        let st = machine.state
        let on = machine.vm != nil
        switch m.action {
        case #selector(togglePause(_:)):
            m.title = st == .paused ? "Resume" : "Pause"
            return st == .running || st == .paused
        case #selector(startZirah(_:)):
            m.isHidden = on || main == nil
            return !on && main != nil
        case #selector(restart(_:)), #selector(shutDown(_:)): return st == .running || st == .paused
        case #selector(turnOff(_:)): return on && st != .saving
        case #selector(shareFolder(_:)), #selector(showSettings(_:)): return main != nil
        default: return true
        }
    }

    // The Dock's menu
    func applicationDockMenu(_ sender: NSApplication) -> NSMenu? {
        guard main != nil else { return nil }
        let menu = NSMenu()
        if machine.state == .paused { menu.addItem(item("Resume", #selector(togglePause(_:)))) }
        else if machine.state == .running { menu.addItem(item("Pause", #selector(togglePause(_:)))) }
        else if machine.vm == nil { menu.addItem(item("Start Zirah", #selector(startZirah(_:)))) }
        if machine.state == .running || machine.state == .paused {
            menu.addItem(item("Restart…", #selector(restart(_:))))
            menu.addItem(item("Shut Down…", #selector(shutDown(_:))))
        }
        menu.items.forEach { $0.keyEquivalent = ""; $0.target = self }
        return menu
    }
}
