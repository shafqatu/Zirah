// Zirah for Mac: where Zirah lives on the Mac, and this app's settings.
//
// ~/Library/Application Support/Zirah (ZIRAH_MAC_HOME instead, for tests):
//   disk.img        Zirah's disk (sparse: it takes only what Zirah uses)
//   efi-vars        the machine's firmware settings
//   machine.json    what must stay the same for a saved machine to carry on
//   saved.vzvmsave  the machine as it was at Quit (deleted once it's carried on)
//   settings.json   this app's settings (Settings…)
//   drops/          files dropped from Finder, until Zirah has copied them
//   download/       the download, until Zirah is set up
//   console.log     what Zirah printed on its console at the last start
import Foundation

enum Paths {
    static let home: URL = {
        if let dir = ProcessInfo.processInfo.environment["ZIRAH_MAC_HOME"], !dir.isEmpty {
            return URL(fileURLWithPath: dir, isDirectory: true)
        }
        return FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Zirah", isDirectory: true)
    }()
    static var disk: URL { home.appendingPathComponent("disk.img") }
    static var efiVars: URL { home.appendingPathComponent("efi-vars") }
    static var machine: URL { home.appendingPathComponent("machine.json") }
    static var saved: URL { home.appendingPathComponent("saved.vzvmsave") }
    static var settings: URL { home.appendingPathComponent("settings.json") }
    static var drops: URL { home.appendingPathComponent("drops", isDirectory: true) }
    static var download: URL { home.appendingPathComponent("download", isDirectory: true) }
    static var consoleLog: URL { home.appendingPathComponent("console.log") }

    static func ensure() {
        try? FileManager.default.createDirectory(at: home, withIntermediateDirectories: true)
        try? FileManager.default.createDirectory(at: drops, withIntermediateDirectories: true)
    }
}

/// Uninstall Zirah… (Settings › About): everything Zirah and this app keep on
/// the Mac, deleted for good, the app itself last. A file the person set Zirah
/// up from is theirs and stays, and so do the shared Mac folders.
enum Uninstall {
    /// What macOS keeps for an app under its bundle id
    static func traces(_ id: String) -> [URL] {
        let lib = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library", isDirectory: true)
        return ["Preferences/\(id).plist", "Saved Application State/\(id).savedState", "Caches/\(id)",
                "HTTPStorages/\(id)", "HTTPStorages/\(id).binarycookies", "WebKit/\(id)",
                "Application Support/\(id)", "Logs/\(id)"].map { lib.appendingPathComponent($0) }
    }

    /// Deletes it all; returns the paths that couldn't be deleted
    static func everything() -> [String] {
        let fm = FileManager.default
        var left: [String] = []
        func remove(_ u: URL) {
            do { try fm.removeItem(at: u) } catch CocoaError.fileNoSuchFile {} catch { left.append(u.path) }
        }
        // Zirah's folder, never one that holds the person's own home
        let home = Paths.home.standardizedFileURL
        let own = fm.homeDirectoryForCurrentUser.standardizedFileURL.path
        if home.pathComponents.count > 3, home.path != own, !own.hasPrefix(home.path + "/") {
            remove(home)
        } else {
            left.append(home.path)
        }
        // Only the files: asking macOS to forget the preferences
        // (removePersistentDomain) makes it write an empty file again
        let id = Bundle.main.bundleIdentifier ?? "org.zirah.mac"
        traces(id).forEach(remove)
        // Whatever macOS still writes as this app goes, goes too, 3 s after it
        let sweep = Process()
        sweep.executableURL = URL(fileURLWithPath: "/bin/sh")
        sweep.arguments = ["-c", "sleep 3; rm -rf -- \"$@\"", "sh"] + traces(id).map(\.path)
        sweep.standardInput = FileHandle.nullDevice
        sweep.standardOutput = FileHandle.nullDevice
        sweep.standardError = FileHandle.nullDevice
        try? sweep.run()
        // The app itself (ZIRAH_MAC_KEEP_APP keeps a test build)
        let app = Bundle.main.bundleURL
        if app.pathExtension == "app", ProcessInfo.processInfo.environment["ZIRAH_MAC_KEEP_APP"] == nil {
            do { try fm.removeItem(at: app) } catch {
                if (try? fm.trashItem(at: app, resultingItemURL: nil)) == nil { left.append(app.path) }
            }
        }
        return left
    }
}

/// A Mac folder Zirah may see (Settings › Shared folders)
struct SharedFolder: Codable, Equatable {
    var path: String
    var readOnly: Bool = true
    /// The name Zirah shows (the folder's own, made unique)
    var name: String

    init(path: String, readOnly: Bool = true, name: String) {
        self.path = path; self.readOnly = readOnly; self.name = name
    }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        path = try c.decode(String.self, forKey: .path)
        name = try c.decode(String.self, forKey: .name)
        readOnly = (try? c.decodeIfPresent(Bool.self, forKey: .readOnly)) ?? true
    }
}

/// One item of a list that is skipped, not fatal, when it can't be read
struct Lenient<T: Decodable>: Decodable {
    let value: T?
    init(from decoder: Decoder) throws { value = try? T(from: decoder) }
}

/// This app's settings, kept in settings.json
struct Settings: Codable, Equatable {
    var memoryGB: Int = 4
    var cpus: Int = 0                    // 0: Zirah for Mac picks (see Machine.cpuCount)
    var diskGB: Int = 64
    var folders: [SharedFolder] = []
    var clipboard = true
    var drops = true
    var fullScreenKeys = true
    var followTimeZone = true
    var followDark = true
    var microphone = false
    /// The look of this app's own pages, as Zirah's (it tells when it changes)
    var look = "Frosted"
    var lookDark = false
    var closeNoteShown = false

    init() {}

    // Each setting read on its own, a missing or odd one left at its default:
    // a settings.json from an older or newer version keeps everything else
    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        func get<T: Decodable>(_ k: CodingKeys, _ into: inout T) { if let v = try? c.decodeIfPresent(T.self, forKey: k) { into = v } }
        get(.memoryGB, &memoryGB); get(.cpus, &cpus); get(.diskGB, &diskGB)
        if let list = try? c.decodeIfPresent([Lenient<SharedFolder>].self, forKey: .folders) { folders = list.compactMap(\.value) }
        get(.clipboard, &clipboard); get(.drops, &drops); get(.fullScreenKeys, &fullScreenKeys)
        get(.followTimeZone, &followTimeZone); get(.followDark, &followDark); get(.microphone, &microphone)
        get(.look, &look); get(.lookDark, &lookDark); get(.closeNoteShown, &closeNoteShown)
    }

    static func load() -> Settings {
        guard let data = try? Data(contentsOf: Paths.settings),
              let s = try? JSONDecoder().decode(Settings.self, from: data) else { return Settings() }
        return s
    }

    func save() {
        let enc = JSONEncoder()
        enc.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let data = try? enc.encode(self) { try? data.write(to: Paths.settings, options: .atomic) }
    }

    /// A name for a new shared folder: its own, or with " 2", " 3"… when taken
    func nameFor(_ url: URL) -> String {
        let base = url.lastPathComponent.isEmpty ? "Mac" : url.lastPathComponent
        let taken = Set(folders.map(\.name))
        if !taken.contains(base) { return base }
        var n = 2
        while taken.contains("\(base) \(n)") { n += 1 }
        return "\(base) \(n)"
    }
}

/// What a saved machine needs to be the same when it carries on: kept from
/// the first start, and the memory and cores it was saved with
struct MachineFacts: Codable {
    var machineIdentifier: Data
    var macAddress: String
    var scanoutWidth: Int
    var scanoutHeight: Int
    var savedMemoryGB: Int?
    var savedCPUs: Int?
    var savedMicrophone: Bool?

    static func load() -> MachineFacts? {
        guard let data = try? Data(contentsOf: Paths.machine) else { return nil }
        return try? JSONDecoder().decode(MachineFacts.self, from: data)
    }

    func save() {
        let enc = JSONEncoder()
        enc.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let data = try? enc.encode(self) { try? data.write(to: Paths.machine, options: .atomic) }
    }
}
