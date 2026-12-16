// SPDX-License-Identifier: GPL-3.0-or-later
import AppKit
import UniformTypeIdentifiers

@MainActor func ask(_ title: String, _ message: String, _ buttons: [String], accessory: NSView? = nil) -> Int {
    let app = NSApplication.shared
    app.setActivationPolicy(.accessory)
    if app.mainMenu == nil {
        let menu = NSMenu(), edit = NSMenu(title: "Edit")
        let item = menu.addItem(withTitle: "Edit", action: nil, keyEquivalent: "")
        item.submenu = edit
        for (name, selector, key) in [("Cut","cut:","x"),("Copy","copy:","c"),("Paste","paste:","v"),("Select All","selectAll:","a")] {
            edit.addItem(withTitle: name, action: NSSelectorFromString(selector), keyEquivalent: key)
        }
        app.mainMenu = menu
    }
    NSApp.activate(ignoringOtherApps: true)
    let alert = NSAlert()
    alert.messageText = title
    alert.informativeText = message
    alert.accessoryView = accessory
    for button in buttons { alert.addButton(withTitle: button) }
    return alert.runModal().rawValue - NSApplication.ModalResponse.alertFirstButtonReturn.rawValue
}
@MainActor final class OperationWindow: NSObject {
    let panel: NSPanel, label: NSTextField
    let bar: NSProgressIndicator
    let task: Process?
    let cancel = NSButton(title: "Cancel",target:nil,action:nil)
    init(_ title: String, conversion: Process? = nil) {
        task = conversion
        panel = NSPanel(contentRect: NSRect(x: 0, y: 0, width: 440, height: 100), styleMask: [.titled], backing: .buffered, defer: false)
        panel.title = title
        label = NSTextField(wrappingLabelWithString: title)
        label.frame = NSRect(x: 20, y: 40, width: 400, height: 44)
        panel.contentView?.addSubview(label)
        bar = NSProgressIndicator(frame: NSRect(x: 20,y: 16,width: conversion == nil ? 400 : 310,height: 14))
        super.init()
        if conversion != nil {
            cancel.frame = NSRect(x: 337, y: 8, width: 86, height: 31)
            cancel.target = self
            cancel.action = #selector(stopImport(_:))
            panel.contentView?.addSubview(cancel)
        }
        bar.style = .bar; bar.isIndeterminate = true; bar.startAnimation(nil)
        panel.contentView?.addSubview(bar)
        panel.center(); panel.makeKeyAndOrderFront(nil)
    }
    @objc private func stopImport(_ sender: NSButton) {
        if let task, task.isRunning {
            sender.isEnabled = false
            label.stringValue = "Cancelling import…"
            task.terminate()
        }
    }
    func show(_ state: GameImportProgress) {
        guard cancel.isEnabled else { return }
        label.stringValue = state.title
        if state.completed > 0 {
            bar.isIndeterminate = false
            bar.maxValue = Double(state.total)
            bar.doubleValue = Double(state.completed)
        }
    }
    func close() { panel.orderOut(nil) }
}
@MainActor func choose(_ prompt: String, dirs: Bool, types: [UTType] = [], multiple: Bool = false) -> [URL] {
    let panel = NSOpenPanel()
    panel.message = prompt; panel.canChooseFiles = !dirs; panel.canChooseDirectories = dirs
    panel.allowsMultipleSelection = multiple
    if !types.isEmpty { panel.allowedContentTypes = types }
    return panel.runModal() == .OK ? panel.urls : []
}
@MainActor func copyOperation(_ title: String, _ job: @escaping (@escaping (String) -> Void) throws -> Void) async throws {
    let window = OperationWindow(title)
    defer { window.close() }
    try await Task.detached {
        var last = Date.distantPast
        try job { message in
            if Date().timeIntervalSince(last) > 0.1 {
                last = Date()
                DispatchQueue.main.async { window.label.stringValue = message }
            }
        }
    }.value
}
@MainActor private func chooseGameSource(_ disc: Bool) -> URL? {
    let types = ["iso","dmg","cdr","toast"].compactMap { UTType(filenameExtension: $0) }
    return choose(disc ? "Select the Mac game disc image" : "Select the Battlefield 1942 installation or its Data folder",
                  dirs: !disc, types: disc ? types : []).first
}
@MainActor func gameSetup(data: URL, client: URL, select: @MainActor (Bool) -> URL? = chooseGameSource) async -> Bool {
    while true {
        let mode = ask("Install Battlefield 1942 game data", "OpenBF42 will copy the original game files into \(data.path). Choose a Mac disc image or the game folder from an installed Mac or Windows copy.", ["Mac Disc Image…", "Installed Game Folder…", "Quit"])
        if mode == 2 || mode < 0 { return false }
        guard let source = select(mode == 0) else { continue }
        do {
            let repair = files.fileExists(atPath: data.path)
            if repair && ask("Replace incomplete game data?", "The existing Data folder will be kept alongside the new installation under a Data-backup name, including any mods it contains.", ["Keep Backup and Install", "Cancel"]) != 0 { continue }
            try await copyOperation("Installing Battlefield 1942") { update in try installGame(source, to: data, client: client, repair: repair, progress: update) }
            let next = ask("Battlefield 1942 is installed", "You can import Battlefield Vietnam or Codename Eagle, or install mods now or later from the OpenBF42 application menu.", ["Play", "Import Games…", "Install Mods…"])
            if next == 1 {
                await importGames(data: data, bin: client.deletingLastPathComponent(), atStartup: true)
            } else if next == 2 {
                do { try await modSetup(data: data) } catch { _ = ask("Mod installation stopped", error.localizedDescription, ["OK"]) }
            }
            return true
        } catch { _ = ask("Unable to install the game data", error.localizedDescription, ["Back"]) }
    }
}
@MainActor func modSetup(data: URL) async throws {
    let choice = ask("Install optional mods", "Select unpacked folders containing init.con, or choose mods from the OpenBF42 mod library.", ["Browse Mod Library…", "Import Folders…", "Cancel"])
    if choice == 1 {
        let folders = choose("Choose one or more unpacked mod folders", dirs: true, multiple: true)
        if folders.isEmpty { return }
        try await copyOperation("Copying mods") { progress in
            for folder in folders { try importMod(folder, data: data, progress: progress) }
        }
    } else if choice == 0 {
        let nearby = data.deletingLastPathComponent().appendingPathComponent("OpenBF42 Mod Library/catalog.json")
        let type = ask("Choose a mod library", "Use a library on this Mac or an OpenBF42 catalog hosted over HTTPS.", ["Local Library…", "Online Library…", "Cancel"])
        let url: URL
        if type == 0 {
            let panel = NSOpenPanel(); panel.canChooseDirectories = true; panel.canChooseFiles = true
            panel.allowedContentTypes = [.json]; panel.message = "Choose catalog.json or its enclosing folder"
            if files.fileExists(atPath: nearby.path) { panel.directoryURL = nearby.deletingLastPathComponent() }
            guard panel.runModal() == .OK, let selected = panel.url else { return }
            url = (try kind(selected)) == .directory ? selected.appendingPathComponent("catalog.json") : selected
        } else if type == 1 {
            let input = NSTextField(frame: NSRect(x: 0,y: 0,width: 380,height: 24))
            input.placeholderString = "https://mods.openbf42.com/catalog.json"
            guard ask("Open an online mod library", "Use the catalog address supplied by the library owner.", ["Open", "Cancel"], accessory: input) == 0 else { return }
            guard let address = URL(string: input.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)), address.scheme == "https", address.host != nil else { throw SetupIssue("Enter an HTTPS catalog URL.") }
            url = address
        } else { return }
        let catalog = try await json(ModCatalog.self, at: url)
        try catalog.validate()
        let boxes = catalog.mods.map { mod -> NSButton in
            let installed = child(data, "Mods").flatMap { child($0, mod.id) } != nil
            let size = ByteCountFormatter.string(fromByteCount: mod.files.reduce(0) { $0 + $1.size }, countStyle: .file)
            let box = NSButton(checkboxWithTitle: "\(mod.name)  ·  \(installed ? "Installed" : size)", target: nil, action: nil)
            box.isEnabled = !installed
            return box
        }
        let stack = NSStackView(views: boxes); stack.orientation = .vertical; stack.alignment = .leading
        stack.frame.size = NSSize(width: max(365, stack.fittingSize.width), height: stack.fittingSize.height)
        let scroll = NSScrollView(frame: NSRect(x: 0, y: 0, width: stack.frame.width + 20, height: min(250, stack.frame.height + 4)))
        scroll.documentView = stack; scroll.hasVerticalScroller = true
        guard ask("Choose mods", "Required mods are included automatically.", ["Continue", "Cancel"], accessory: scroll) == 0 else { return }
        let ids = zip(catalog.mods, boxes).compactMap { $1.state == .on ? $0.id : nil }
        let mods = try catalog.order(ids, data: data)
        guard !mods.isEmpty else { return }
        let size = ByteCountFormatter.string(fromByteCount: mods.flatMap(\.files).reduce(0) { $0 + $1.size }, countStyle: .file)
        guard ask("Install \(size) of mod data?", mods.map(\.name).joined(separator: "\n"), ["Install", "Cancel"]) == 0 else { return }
        let window = OperationWindow("Installing mods")
        defer { window.close() }
        try await installPackages(mods, from: url, into: data) { message in DispatchQueue.main.async { window.label.stringValue = message } }
    } else { return }
    _ = ask("Mods installed", "Open Custom Game in OpenBF42 to activate a mod. If the client is already running, restart it to refresh the list.", ["OK"])
}

@MainActor func runSetupInterface(_ work: @escaping @MainActor () async -> Int32) -> Never {
    // Modal panels run nested event loops. Keep AppKit's outer loop alive when a
    // panel closes and the workflow suspends for a copy, mount or download.
    let app = NSApplication.shared
    app.setActivationPolicy(.accessory)
    Task { @MainActor in exit(await work()) }
    app.run()
    exit(1)
}

#if !SETUP_UI_TEST
@main
#endif
enum Setup {
    @MainActor static func main() {
        let args = Array(CommandLine.arguments.dropFirst())
        if ["setup", "mods", "updates", "games"].contains(args.first ?? "") {
            runSetupInterface { await run(args) }
        }
        Task { exit(await run(args)) }
        dispatchMain()
    }

    @MainActor static func run(_ args: [String]) async -> Int32 {
        func path(_ i: Int) -> URL { URL(fileURLWithPath: args[i]).standardizedFileURL }
        do {
            switch (args.first, args.count) {
            case ("setup", 3): return await gameSetup(data: path(1), client: path(2)) ? 0 : 2
            case ("games", 2):
                await importGames(data: path(1), bin: Bundle.main.executableURL!.deletingLastPathComponent())
            case ("mods", 2): try await modSetup(data: path(1))
            case ("updates", 4): try await checkUpdates(app: path(1), pid: Int32(args[2]) ?? 0, manual: args[3] == "manual")
            case ("import-game", 4): try installGame(path(1), to: path(2), client: path(3), progress: { _ in })
            case ("import-mod", 3): try importMod(path(1), data: path(2), progress: { _ in })
            case ("install-library", 4):
                guard let url = args[1].hasPrefix("https://") ? URL(string: args[1]) : path(1) else { throw SetupIssue("Invalid catalog URL.") }
                let catalog = try await json(ModCatalog.self, at: url)
                try catalog.validate()
                let plan = try catalog.order([args[3]], data: path(2))
                try await installPackages(plan, from: url, into: path(2), progress: { _ in })
                print("Installed:", plan.map(\.id).joined(separator: ", "))
            case ("stage-official-update", 4):
                let releases = try await json([Release].self, at: releasesAPI)
                guard let update = availableUpdate(releases, after: Int(args[1]) ?? 0) else { throw SetupIssue("No matching update.") }
                print(try await stageUpdate(update, app: path(2), stage: path(3)).path)
            case ("release-check", 3):
                let url = args[1] == "official" ? releasesAPI : path(1)
                let releases = try await json([Release].self, at: url)
                print(availableUpdate(releases, after: Int(args[2]) ?? 0)?.build.description ?? "current")
            default: throw SetupIssue("Unknown setup action.")
            }
        } catch {
            fputs("OpenBF42 Setup: \(error.localizedDescription)\n", stderr)
            if args.first == "mods" || args.first == "updates" {
                _ = ask("OpenBF42 could not finish", error.localizedDescription, ["OK"])
            }
            return 1
        }
        return 0
    }
}
