// Zirah for Mac: what Zirah is told about the Mac it runs on, and what
// setup needs to know (memory, space, the chip).
import AppKit
import Carbon

enum HostInfo {
    /// Apple's chips: Zirah for Mac runs only there
    static var appleSilicon: Bool {
        var value: Int32 = 0
        var size = MemoryLayout<Int32>.size
        // Also true for this app running under Rosetta on Apple silicon
        if sysctlbyname("hw.optional.arm64", &value, &size, nil, 0) == 0 { return value == 1 }
        return false
    }

    static var chipName: String {
        var size = 0
        sysctlbyname("machdep.cpu.brand_string", nil, &size, nil, 0)
        var buf = [CChar](repeating: 0, count: max(size, 1))
        sysctlbyname("machdep.cpu.brand_string", &buf, &size, nil, 0)
        return String(cString: buf)
    }

    static var macOSVersion: String {
        let v = ProcessInfo.processInfo.operatingSystemVersion
        return v.patchVersion > 0 ? "\(v.majorVersion).\(v.minorVersion).\(v.patchVersion)" : "\(v.majorVersion).\(v.minorVersion)"
    }

    static var memoryBytes: UInt64 { ProcessInfo.processInfo.physicalMemory }
    static var cores: Int { ProcessInfo.processInfo.activeProcessorCount }

    /// Free space where Zirah lives (what macOS would make room for, too)
    static func freeBytes(at url: URL = Paths.home) -> Int64 {
        var probe = url
        while !FileManager.default.fileExists(atPath: probe.path), probe.pathComponents.count > 1 { probe.deleteLastPathComponent() }
        let values = try? probe.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey, .volumeTotalCapacityKey])
        return values?.volumeAvailableCapacityForImportantUsage ?? 0
    }

    static func totalBytes(at url: URL = Paths.home) -> Int64 {
        var probe = url
        while !FileManager.default.fileExists(atPath: probe.path), probe.pathComponents.count > 1 { probe.deleteLastPathComponent() }
        return Int64((try? probe.resourceValues(forKeys: [.volumeTotalCapacityKey]))?.volumeTotalCapacity ?? 0)
    }

    /// What a file takes on the disk (a sparse disk file: only what Zirah wrote)
    static func allocatedBytes(_ url: URL) -> Int64 {
        let v = try? url.resourceValues(forKeys: [.totalFileAllocatedSizeKey, .fileAllocatedSizeKey])
        return Int64(v?.totalFileAllocatedSize ?? v?.fileAllocatedSize ?? 0)
    }

    /// FileVault: Zirah's disk is a file on the Mac's, so this is its lock
    static let fileVault: Bool = {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/usr/bin/fdesetup")
        p.arguments = ["isactive"]
        let out = Pipe()
        p.standardOutput = out
        p.standardError = FileHandle.nullDevice
        do { try p.run() } catch { return false }
        p.waitUntilExit()
        let text = String(data: out.fileHandleForReading.readDataToEndOfFile(), encoding: .utf8) ?? ""
        return text.trimmingCharacters(in: .whitespacesAndNewlines) == "true"
    }()

    static var dark: Bool {
        NSApp.effectiveAppearance.bestMatch(from: [.darkAqua, .aqua]) == .darkAqua
    }

    static var timeZone: String { TimeZone.current.identifier }

    /// "en_GB": the Mac's first language with the Mac's region, as glibc names locales
    static var language: String {
        let first = Locale.preferredLanguages.first ?? "en-US"
        let parts = first.split(separator: "-").map(String.init)
        let lang = parts.first?.lowercased() ?? "en"
        // "zh-Hans-CN", "sr-Latn-RS": the region is the last part in capitals
        let region = parts.dropFirst().last(where: { $0.count == 2 && $0 == $0.uppercased() })
            ?? Locale.current.region?.identifier ?? "US"
        return "\(lang)_\(region)"
    }

    static var region: String { Locale.current.region?.identifier ?? "US" }

    /// The Mac's keyboard as Zirah (XKB) names it. Unknown ones: none, and
    /// Zirah keeps its own.
    static var keyboard: (layout: String, variant: String)? {
        guard let src = TISCopyCurrentKeyboardLayoutInputSource()?.takeRetainedValue(),
              let ptr = TISGetInputSourceProperty(src, kTISPropertyInputSourceID) else { return nil }
        let id = Unmanaged<CFString>.fromOpaque(ptr).takeUnretainedValue() as String
        let name = id.replacingOccurrences(of: "com.apple.keylayout.", with: "")
        let table: [String: (String, String)] = [
            "US": ("us", ""), "ABC": ("us", ""), "USExtended": ("us", ""), "USInternational-PC": ("us", "intl"),
            "British": ("gb", ""), "British-PC": ("gb", ""), "Australian": ("us", ""), "Canadian": ("us", ""),
            "Irish": ("ie", ""), "Dvorak": ("us", "dvorak"), "Colemak": ("us", "colemak"),
            "German": ("de", "mac"), "Swiss German": ("ch", "de_mac"), "Austrian": ("at", "mac"),
            "French": ("fr", "mac"), "French-PC": ("fr", ""), "Swiss French": ("ch", "fr_mac"), "Belgian": ("be", ""),
            "Canadian-CSA": ("ca", ""), "Spanish": ("es", "mac"), "Spanish-ISO": ("es", ""), "Italian": ("it", "mac"),
            "Italian-Pro": ("it", "mac"), "Portuguese": ("pt", "mac"), "Brazilian": ("br", ""), "Brazilian-ABNT2": ("br", ""),
            "Dutch": ("nl", "mac"), "Swedish": ("se", "mac"), "Swedish-Pro": ("se", "mac"), "Norwegian": ("no", "mac"),
            "Danish": ("dk", "mac"), "Finnish": ("fi", "mac"), "Icelandic": ("is", "mac"), "Polish": ("pl", ""),
            "PolishPro": ("pl", ""), "Czech": ("cz", ""), "Czech-QWERTY": ("cz", "qwerty"), "Slovak": ("sk", ""),
            "Hungarian": ("hu", ""), "Romanian": ("ro", ""), "Turkish": ("tr", ""), "Turkish-QWERTY-PC": ("tr", ""),
            "Greek": ("gr", ""), "Russian": ("ru", "mac"), "RussianWin": ("ru", ""), "Ukrainian": ("ua", ""),
            "Hebrew": ("il", ""), "Arabic": ("ara", "mac"), "Persian": ("ir", ""), "Urdu": ("pk", "urd-phonetic"),
            "Hindi": ("in", "bolnagri"), "Devanagari": ("in", "bolnagri"), "Japanese": ("jp", ""), "Korean": ("kr", ""),
        ]
        guard let (layout, variant) = table[name] else { return nil }
        return (layout, variant)
    }

    static let appVersion: String = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "1.0"
}
