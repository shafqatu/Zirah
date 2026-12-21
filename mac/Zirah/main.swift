// Zirah for Mac: Zirah in a window on Apple silicon Macs (see AppDelegate.swift)
import AppKit

let app = NSApplication.shared
app.setActivationPolicy(.regular)
let delegate = AppDelegate()
app.delegate = delegate
app.run()
