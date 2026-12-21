// Zirah for Mac: Zirah's machine, on Apple's Virtualization framework.
// It starts from its disk, or carries on from where Quit saved it; pauses;
// saves itself at Quit; shuts down through Zirah (or is turned off).
import AppKit
import Virtualization

final class Machine: NSObject, VZVirtualMachineDelegate {
    enum State: Equatable {
        case off, starting, running, paused, saving, stopping
        case failed(String)
    }

    private(set) var vm: VZVirtualMachine?
    private(set) var state: State = .off { didSet { if state != oldValue { onState?(state) } } }
    var onState: ((State) -> Void)?
    /// The machine stopped by itself (Zirah shut down)
    var onStopped: (() -> Void)?
    /// The shared folders' device, changed while Zirah runs
    private var folderDevice: VZVirtioFileSystemDevice?
    let link = Link()
    /// Whether this machine can be saved at Quit (Apple's framework says)
    private(set) var canSave = false
    /// The memory and cores it runs with now (a change waits for the next start)
    private(set) var runningMemoryGB = 0
    private(set) var runningCPUs = 0
    private(set) var runningMicrophone = false
    /// Zirah said it's restarting: Apple's machines stop instead, so it's started again
    var restartPending = false
    private(set) var resumedFromSave = false

    static var cpuCount: Int {
        let s = Settings.load().cpus
        let want = s > 0 ? s : min(4, max(2, HostInfo.cores / 2))
        return min(max(want, 1), VZVirtualMachineConfiguration.maximumAllowedCPUCount, HostInfo.cores)
    }

    // ------------------------------------------------------------ configuration

    private func facts() -> MachineFacts {
        if let f = MachineFacts.load() { return f }
        // The first start: who this machine is, kept for good. The screen
        // starts at the Mac's screen size; the window then sets it.
        let screen = NSScreen.main
        let scale = screen?.backingScaleFactor ?? 2
        let size = screen?.visibleFrame.size ?? NSSize(width: 1440, height: 900)
        let f = MachineFacts(machineIdentifier: VZGenericMachineIdentifier().dataRepresentation,
                             macAddress: VZMACAddress.randomLocallyAdministered().string,
                             scanoutWidth: min(Int(size.width * scale), 5120), scanoutHeight: min(Int(size.height * scale), 2880))
        f.save()
        return f
    }

    /// For tests only: devices to leave out (ZIRAH_MAC_LEAVE_OUT=balloon,sound,vsock,fs,link,serial)
    static let leaveOut = Set((ProcessInfo.processInfo.environment["ZIRAH_MAC_LEAVE_OUT"] ?? "").split(separator: ",").map(String.init))

    private func configuration(memoryGB: Int, cpus: Int, microphone: Bool, folders: [SharedFolder]) throws -> VZVirtualMachineConfiguration {
        let f = facts()
        let c = VZVirtualMachineConfiguration()
        c.cpuCount = cpus
        c.memorySize = min(UInt64(memoryGB) << 30, VZVirtualMachineConfiguration.maximumAllowedMemorySize)

        let platform = VZGenericPlatformConfiguration()
        if let id = VZGenericMachineIdentifier(dataRepresentation: f.machineIdentifier) { platform.machineIdentifier = id }
        c.platform = platform
        let boot = VZEFIBootLoader()
        boot.variableStore = FileManager.default.fileExists(atPath: Paths.efiVars.path)
            ? VZEFIVariableStore(url: Paths.efiVars)
            : try VZEFIVariableStore(creatingVariableStoreAt: Paths.efiVars)
        c.bootLoader = boot

        let disk = try VZDiskImageStorageDeviceAttachment(url: Paths.disk, readOnly: false, cachingMode: .automatic, synchronizationMode: .fsync)
        c.storageDevices = [VZVirtioBlockDeviceConfiguration(attachment: disk)]

        let net = VZVirtioNetworkDeviceConfiguration()
        net.attachment = VZNATNetworkDeviceAttachment()
        if let mac = VZMACAddress(string: f.macAddress) { net.macAddress = mac }
        c.networkDevices = [net]

        let gpu = VZVirtioGraphicsDeviceConfiguration()
        gpu.scanouts = [VZVirtioGraphicsScanoutConfiguration(widthInPixels: f.scanoutWidth, heightInPixels: f.scanoutHeight)]
        c.graphicsDevices = [gpu]
        c.keyboards = [VZUSBKeyboardConfiguration()]
        c.pointingDevices = [VZUSBScreenCoordinatePointingDeviceConfiguration()]
        c.entropyDevices = [VZVirtioEntropyDeviceConfiguration()]
        if !Machine.leaveOut.contains("balloon") { c.memoryBalloonDevices = [VZVirtioTraditionalMemoryBalloonDeviceConfiguration()] }
        if !Machine.leaveOut.contains("vsock") { c.socketDevices = [VZVirtioSocketDeviceConfiguration()] }

        let sound = VZVirtioSoundDeviceConfiguration()
        let out = VZVirtioSoundDeviceOutputStreamConfiguration()
        out.sink = VZHostAudioOutputStreamSink()
        var streams: [VZVirtioSoundDeviceStreamConfiguration] = [out]
        if microphone {
            let input = VZVirtioSoundDeviceInputStreamConfiguration()
            input.source = VZHostAudioInputStreamSource()
            streams.append(input)
        }
        sound.streams = streams
        if !Machine.leaveOut.contains("sound") { c.audioDevices = [sound] }

        // The Mac's shared folders (tag "mac", none until some are added) and
        // files dropped from Finder (read only), mounted by zirah-mac
        let shared = VZVirtioFileSystemDeviceConfiguration(tag: "mac")
        shared.share = Machine.share(folders)
        let drops = VZVirtioFileSystemDeviceConfiguration(tag: "zirah-drops")
        drops.share = VZSingleDirectoryShare(directory: VZSharedDirectory(url: Paths.drops, readOnly: true))
        if !Machine.leaveOut.contains("fs") { c.directorySharingDevices = [shared, drops] }

        // Zirah's console, for "Show start-up log" and tests (ZIRAH_MAC_CONSOLE: a FIFO for typing in)
        FileManager.default.createFile(atPath: Paths.consoleLog.path, contents: nil)
        let serial = VZVirtioConsoleDeviceSerialPortConfiguration()
        var input: FileHandle?
        if let fifo = ProcessInfo.processInfo.environment["ZIRAH_MAC_CONSOLE"], !fifo.isEmpty {
            let fd = open(fifo, O_RDWR)
            if fd >= 0 { input = FileHandle(fileDescriptor: fd, closeOnDealloc: true) }
        }
        serial.attachment = VZFileHandleSerialPortAttachment(fileHandleForReading: input,
                                                             fileHandleForWriting: try FileHandle(forWritingTo: Paths.consoleLog))
        c.serialPorts = [serial]

        try c.validate()
        return c
    }

    static func share(_ folders: [SharedFolder]) -> VZDirectoryShare {
        var dirs: [String: VZSharedDirectory] = [:]
        for f in folders where FileManager.default.fileExists(atPath: f.path) {
            dirs[f.name] = VZSharedDirectory(url: URL(fileURLWithPath: f.path, isDirectory: true), readOnly: f.readOnly)
        }
        return VZMultipleDirectoryShare(directories: dirs)
    }

    // ------------------------------------------------------------ start and stop

    /// Starts Zirah: from where Quit saved it when it can, else from its disk
    func start() {
        guard vm == nil || state == .off || { if case .failed = state { return true }; return false }() else { return }
        Paths.ensure()
        // Files dropped earlier that Zirah never took
        if let old = try? FileManager.default.contentsOfDirectory(at: Paths.drops, includingPropertiesForKeys: nil) {
            old.forEach { try? FileManager.default.removeItem(at: $0) }
        }
        let settings = Settings.load()
        var f = facts()
        let fromSave = FileManager.default.fileExists(atPath: Paths.saved.path)
        // A saved machine carries on with what it was saved with
        let memory = fromSave ? (f.savedMemoryGB ?? settings.memoryGB) : settings.memoryGB
        let cpus = fromSave ? (f.savedCPUs ?? Machine.cpuCount) : Machine.cpuCount
        let mic = fromSave ? (f.savedMicrophone ?? settings.microphone) : settings.microphone
        do {
            let config = try configuration(memoryGB: memory, cpus: cpus, microphone: mic, folders: settings.folders)
            #if arch(arm64)
            canSave = (try? config.validateSaveRestoreSupport()) != nil
            #else
            canSave = false
            #endif
            let machine = VZVirtualMachine(configuration: config)
            machine.delegate = self
            vm = machine
            folderDevice = machine.directorySharingDevices.first as? VZVirtioFileSystemDevice
            runningMemoryGB = memory
            runningCPUs = cpus
            runningMicrophone = mic
            state = .starting
            #if arch(arm64)
            let carryOn = fromSave
            #else
            let carryOn = false   // (Intel Macs never get this far: setup says Zirah needs Apple silicon)
            #endif
            if carryOn {
                #if arch(arm64)
                machine.restoreMachineStateFrom(url: Paths.saved) { [weak self] error in
                    DispatchQueue.main.async {
                        guard let self else { return }
                        // Never twice: carrying on from it again after Zirah wrote to its disk would damage it
                        try? FileManager.default.removeItem(at: Paths.saved)
                        f.savedMemoryGB = nil; f.savedCPUs = nil; f.savedMicrophone = nil
                        f.save()
                        if let error {
                            NSLog("Zirah: couldn't carry on from the saved machine: \(error.localizedDescription)")
                            // A fresh machine: the one that failed to restore can't start any more
                            self.vm = nil
                            self.state = .off
                            self.coldStart(note: true)
                            return
                        }
                        machine.resume { r in
                            DispatchQueue.main.async {
                                switch r {
                                case .success:
                                    self.resumedFromSave = true
                                    self.state = .running
                                    self.attachLink()
                                case .failure(let e): self.state = .failed(e.localizedDescription)
                                }
                            }
                        }
                    }
                }
                #endif
            } else {
                machine.start { [weak self] r in
                    DispatchQueue.main.async {
                        switch r {
                        case .success:
                            self?.state = .running
                            self?.attachLink()
                        case .failure(let e): self?.state = .failed(e.localizedDescription)
                        }
                    }
                }
            }
        } catch {
            state = .failed(error.localizedDescription)
        }
    }

    /// When the saved machine couldn't carry on: Zirah starts from its disk, as after a power cut
    var startedFreshAfterSave = false
    private func coldStart(note: Bool) {
        startedFreshAfterSave = note
        start()
    }

    private func attachLink() {
        if Machine.leaveOut.contains("link") { return }
        if let socket = vm?.socketDevices.first as? VZVirtioSocketDevice { link.start(socket) }
    }

    func pause() {
        guard let vm, state == .running, vm.canPause else { return }
        vm.pause { [weak self] r in
            DispatchQueue.main.async { if case .success = r { self?.state = .paused } }
        }
    }

    func resume(_ done: (() -> Void)? = nil) {
        guard let vm, state == .paused, vm.canResume else { return }
        vm.resume { [weak self] r in
            DispatchQueue.main.async {
                if case .success = r { self?.state = .running }
                done?()
            }
        }
    }

    /// Quit: Zirah flushes its disk, the machine pauses and is saved, so the
    /// next open carries on from here. `done(true)` once saved (or nothing to save).
    func saveForQuit(_ done: @escaping (Bool) -> Void) {
        guard let vm, state == .running || state == .paused else { done(true); return }
        guard canSave else { done(false); return }
        let finish = { [weak self] in
            guard let self else { return }
            self.state = .saving
            let save = {
                self.link.stop()
                #if arch(arm64)
                vm.saveMachineStateTo(url: Paths.saved) { error in
                    DispatchQueue.main.async {
                        if let error {
                            NSLog("Zirah: couldn't save the machine: \(error.localizedDescription)")
                            try? FileManager.default.removeItem(at: Paths.saved)
                            done(false)
                            return
                        }
                        var f = self.facts()
                        f.savedMemoryGB = self.runningMemoryGB
                        f.savedCPUs = self.runningCPUs
                        f.savedMicrophone = self.runningMicrophone
                        f.save()
                        done(true)
                    }
                }
                #else
                done(false)
                #endif
            }
            if vm.state == .paused { save() } else {
                vm.pause { r in DispatchQueue.main.async { if case .success = r { save() } else { done(false) } } }
            }
        }
        // Zirah writes out what's waiting for its disk first (at most 3 seconds)
        if link.connected && state == .running {
            var called = false
            let once = { if !called { called = true; finish() } }
            syncWaiter = once
            link.send(["t": "sync"])
            DispatchQueue.main.asyncAfter(deadline: .now() + 3) { once() }
        } else {
            finish()
        }
    }
    private var syncWaiter: (() -> Void)?
    func synced() { syncWaiter?(); syncWaiter = nil }

    /// Shut Down…: Zirah shuts down by itself, as from its own power menu
    func shutDown(restart: Bool = false) {
        guard let vm else { return }
        if state == .paused { resume { [weak self] in self?.shutDown(restart: restart) }; return }
        state = .stopping
        restartPending = restart
        if link.connected {
            link.send(["t": restart ? "restart" : "shutdown"])
        } else if vm.canRequestStop {
            try? vm.requestStop()
        }
        // Not stopped after two minutes: off
        DispatchQueue.main.asyncAfter(deadline: .now() + 120) { [weak self] in
            if self?.state == .stopping && !restart { self?.turnOff() }
        }
    }

    /// Zirah said hello. After a restart that's the end of it: Apple's
    /// framework restarts a Linux guest in place (no guestDidStop), so this
    /// is the only sign the restart is done.
    func guestStarted() {
        restartPending = false   // also after a restart from Zirah's own power menu
        if state == .stopping, vm != nil { state = .running }
    }

    /// Turn Off Now: like pulling the plug
    func turnOff() {
        guard let vm, vm.canStop else { return }
        link.stop()
        vm.stop { [weak self] _ in DispatchQueue.main.async { self?.stoppedNow() } }
    }

    private func stoppedNow() {
        link.stop()
        vm = nil
        folderDevice = nil
        state = .off
        onStopped?()
        if restartPending {
            restartPending = false
            startedFreshAfterSave = false
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) { [weak self] in self?.start() }
        }
    }

    // ------------------------------------------------------------ folders

    /// Shared folders, changed while Zirah runs
    func updateFolders(_ folders: [SharedFolder]) {
        folderDevice?.share = Machine.share(folders)
    }

    // ------------------------------------------------------------ VZVirtualMachineDelegate

    func guestDidStop(_ virtualMachine: VZVirtualMachine) {
        DispatchQueue.main.async { self.stoppedNow() }
    }

    func virtualMachine(_ virtualMachine: VZVirtualMachine, didStopWithError error: Error) {
        DispatchQueue.main.async {
            self.link.stop()
            self.vm = nil
            self.state = .failed(error.localizedDescription)
        }
    }
}
