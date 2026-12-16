// SPDX-License-Identifier: GPL-3.0-or-later
import AppKit
import Darwin

enum LocalGame: String, CaseIterable {
    case vietnam = "bfv", eagle = "ce"
    var title: String { self == .eagle ? "Codename Eagle" : "Battlefield Vietnam" }
    var folder: String { self == .eagle ? "Codename_Eagle" : "BFVietnam" }
    var details: String {
        self == .eagle ? "PC version 1.43  ·  About 700 MB" : "PC version 1.2  ·  About 2.8 GB"
    }
    var prompt: String {
        self == .eagle ? "Select the Codename Eagle folder containing CE.EXE and LEVELS.NFO."
                       : "Select the Battlefield Vietnam installation containing Mods/BfVietnam/Archives."
    }
    func source(_ selected: URL) throws -> URL {
        let dir = selected.standardizedFileURL.resolvingSymlinksInPath()
        if self == .eagle {
            guard ["ce.exe", "levels.nfo"].allSatisfy({ name in
                guard let file = child(dir, name) else { return false }
                return (try? kind(file)) == .regular
            }) else { throw SetupIssue(prompt) }
            return dir
        }
        for root in [dir, dir.deletingLastPathComponent(), dir.deletingLastPathComponent().deletingLastPathComponent()] {
            if let mods = child(root, "Mods"), let game = child(mods, folder),
               [root, mods, game].contains(where: { $0.path == dir.path }),
               let archives = child(game, "Archives"), let ns = child(archives, folder),
               let levels = child(ns, "Levels"), try kind(levels) == .directory { return root }
        }
        throw SetupIssue(prompt)
    }
    func generated(_ mod: URL) -> Bool {
        let marker = mod.appendingPathComponent(".openbf42-\(rawValue)-import")
        let stamp = self == .eagle ? "OpenBF42 local Codename Eagle map import\n" : "OpenBF42 local Battlefield Vietnam import\n"
        return (try? kind(mod)) == .directory && (try? kind(marker)) == .regular &&
            (try? Data(contentsOf: marker)) == Data(stamp.utf8)
    }
}

struct GameImportProgress {
    var total = 0, completed = 0
    var title = "Preparing shared game files…"
    mutating func read(_ line: String, game: LocalGame) {
        if line.hasPrefix("Levels "), let count = Int(line.dropFirst(7)), count > 0 {
            total = count
        } else if total > completed && (game == .vietnam ? line.hasPrefix("Imported ") : line.contains(": CE_") && line.hasSuffix(".rfa")) {
            completed += 1
            let name = game == .vietnam ? String(line.dropFirst(9)) : String(line.components(separatedBy: ": CE_").last!.dropLast(4))
            title = "\(completed) of \(total) maps  ·  " + name.replacingOccurrences(of: "_", with: " ")
        }
    }
}

func conversionDestination(_ game: LocalGame, data: URL) throws -> URL {
    guard let mods = child(data, "Mods"), let host = child(mods, "BF1942"),
          child(host.resolvingSymlinksInPath(), "Archives") != nil else { throw SetupIssue("Install Battlefield 1942 first.") }
    if let current = child(mods, game.folder) {
        guard game.generated(current) else {
            throw SetupIssue("A separate folder named \(game.folder) already exists in Mods. OpenBF42 will leave it untouched. Move it elsewhere before importing.")
        }
        return current
    }
    return mods.appendingPathComponent(game.folder, isDirectory: true)
}

// Build alongside Mods so that Custom Game can never discover half an import.
// A refresh uses a single atomic exchange. Keep the previous copy outside Mods.
func importInstalledGame(_ game: LocalGame, selected: URL, data: URL, bin: URL,
                         replace: Bool, task: Process, progress: (GameImportProgress) -> Void) throws -> URL? {
    let source = try game.source(selected)
    let root = data.standardizedFileURL.resolvingSymlinksInPath()
    guard !root.pathComponents.starts(with: source.pathComponents),
          !source.pathComponents.starts(with: root.pathComponents) else {
        throw SetupIssue("Select the original game installation outside OpenBF42’s Data folder.")
    }
    let lock = open(root.path, O_RDONLY | O_DIRECTORY | O_CLOEXEC)
    guard lock >= 0 else { throw SetupIssue("Unable to open the installed Battlefield 1942 data.") }
    defer { close(lock) }
    guard flock(lock, LOCK_EX | LOCK_NB) == 0 else { throw SetupIssue("Another game import is in progress.") }
    let target = try conversionDestination(game, data: root)
    let existing = files.fileExists(atPath: target.path)
    guard existing == replace else { throw SetupIssue("The installed games changed. Please select the game again.") }
    let stage = try temp(root)
    defer { try? files.removeItem(at: stage) }
    let mod = stage.appendingPathComponent(game.folder)
    task.executableURL = bin.appendingPathComponent("OpenBF42Import")
    task.arguments = [game.rawValue,source.path,root.path,mod.path]
    task.currentDirectoryURL = stage
    task.environment = ["LC_CTYPE":"UTF-8","PATH":"/usr/bin:/bin","OPENBF42_TEST_SILENT":"1"]
    let output = Pipe()
    task.standardInput = FileHandle.nullDevice
    task.standardOutput = output
    task.standardError = output
    var state = GameImportProgress(), pending = Data(), lastError = ""
    progress(state)
    try task.run()
    while true {
        let chunk = output.fileHandleForReading.availableData
        if chunk.isEmpty { break }
        pending.append(chunk)
        while let newline = pending.firstIndex(of: 10) {
            let line = String(decoding: pending[..<newline], as: UTF8.self)
            pending.removeSubrange(...newline)
            state.read(line, game: game)
            if line.contains("Error: ") { lastError = String(line.suffix(350)) }
            progress(state)
        }
        if pending.count > 4096 { pending = Data(pending.suffix(4096)) }
    }
    task.waitUntilExit()
    if task.terminationReason == .uncaughtSignal && task.terminationStatus == SIGTERM { throw CancellationError() }
    let levels = mod.appendingPathComponent("Archives/Bf1942/Levels")
    guard task.terminationStatus == 0, game.generated(mod), state.total > 0, state.completed == state.total,
          (try? kind(mod.appendingPathComponent("init.con"))) == .regular,
          (try? children(levels).filter({ $0.pathExtension.lowercased() == "rfa" }).count) == state.total else {
        throw SetupIssue("Check that the \(game.title) installation is complete and there is enough free disk space." +
                         (lastError.isEmpty ? "" : "\n\n" + lastError))
    }
    if !existing {
        try commit(mod,target)
        return nil
    }
    guard game.generated(target) else { throw SetupIssue("The destination changed during conversion.") }
    let backup = root.appendingPathComponent("\(game.folder)-backup-" + UUID().uuidString)
    try commit(mod,backup)
    guard renamex_np(backup.path,target.path,UInt32(RENAME_SWAP)) == 0 else {
        try? files.removeItem(at: backup)
        throw SetupIssue("Could not replace the previous import. It remains installed.")
    }
    return backup
}

@MainActor final class GamePicker: NSObject {
    let view = NSView(frame: NSRect(x: 0, y: 0, width: 348, height: 154))
    var selected = LocalGame.vietnam
    private var controls = [NSButton]()
    init(data: URL) {
        super.init()
        let mods = child(data, "Mods")
        let base = NSTextField(labelWithString: "Battlefield 1942   ·   Installed")
        base.font = .systemFont(ofSize: 12, weight: .medium)
        base.textColor = .secondaryLabelColor
        base.frame = NSRect(x: 0,y: 131,width: 320,height: 19)
        view.addSubview(base)
        let line = NSBox(frame: NSRect(x: 0,y: 120,width: 348,height: 1))
        line.boxType = .separator
        view.addSubview(line)
        for (index,game) in LocalGame.allCases.enumerated() {
            let installed = mods.flatMap { child($0, game.folder) } != nil
            let y = 87 - CGFloat(index) * 56
            let button = NSButton(radioButtonWithTitle: game.title, target: self, action: #selector(selectGame(_:)))
            button.tag = index
            button.font = .systemFont(ofSize: 14, weight: .medium)
            button.frame = NSRect(x: 0,y: y,width: 345,height: 24)
            button.state = selected == game ? .on : .off
            controls.append(button)
            view.addSubview(button)
            let detail = NSTextField(labelWithString: game.details + (installed ? "  ·  Installed" : ""))
            detail.font = .systemFont(ofSize: 12)
            detail.textColor = .secondaryLabelColor
            detail.frame = NSRect(x: 22,y: y-19,width: 324,height: 18)
            view.addSubview(detail)
        }
    }
    @objc func selectGame(_ sender: NSButton) {
        selected = LocalGame.allCases[sender.tag]
        for button in controls { button.state = button === sender ? .on : .off }
    }
}

@MainActor func importGames(data: URL, bin: URL, atStartup: Bool = false,
                             chooseFolder: @MainActor (LocalGame) -> URL? = { choose($0.prompt, dirs: true).first }) async {
    while true {
        let picker = GamePicker(data: data)
        guard ask("Import Games", "Choose a game, then select its installed folder. OpenBF42 will create a local copy for Custom Game and leave the original files in place.",
                  ["Choose Folder…","Cancel"], accessory: picker.view) == 0 else { return }
        let game = picker.selected
        guard let source = chooseFolder(game) else { continue }
        do {
            _ = try game.source(source)
            let dest = try conversionDestination(game, data: data)
            let replace = files.fileExists(atPath: dest.path)
            if replace && ask("Refresh \(game.title)?", "The current copy will be backed up outside Mods. The new import will use files from the selected folder.",
                              ["Back Up and Import","Cancel"]) != 0 { continue }
            let task = Process()
            let backup: URL?
            let window = OperationWindow("Importing \(game.title)", conversion: task)
            do {
                defer { window.close() }
                backup = try await Task.detached {
                    try importInstalledGame(game, selected: source, data: data, bin: bin, replace: replace, task: task) { state in
                        DispatchQueue.main.async { window.show(state) }
                    }
                }.value
            }
            let next = atStartup ? "Choose Custom Game after launch" : "Open or reopen Custom Game"
            let message = "\(next), select \(game.title) and choose Activate." + (backup.map { "\n\nPrevious copy saved in \($0.lastPathComponent) beside Mods." } ?? "")
            if ask("\(game.title) is ready", message, ["Done","Import Another…"]) != 1 { return }
        } catch is CancellationError {
            return
        } catch {
            if ask("Unable to import \(game.title)",error.localizedDescription,["Try Again","Cancel"]) != 0 { return }
        }
    }
}
