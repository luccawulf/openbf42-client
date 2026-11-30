// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation
import CryptoKit
import Darwin

let files = FileManager.default
struct SetupIssue: LocalizedError {
    let errorDescription: String?
    init(_ message: String) { errorDescription = message }
}

func children(_ dir: URL) throws -> [URL] {
    try files.contentsOfDirectory(at: dir, includingPropertiesForKeys: [.fileResourceTypeKey], options: [.skipsHiddenFiles])
}
func child(_ dir: URL, _ name: String) -> URL? {
    (try? children(dir))?.first { $0.lastPathComponent.caseInsensitiveCompare(name) == .orderedSame }
}
func kind(_ url: URL) throws -> URLFileResourceType? {
    try url.resourceValues(forKeys: [.fileResourceTypeKey]).fileResourceType
}
func mkdir(_ dir: URL) throws { try files.createDirectory(at: dir, withIntermediateDirectories: true) }
func temp(_ parent: URL) throws -> URL {
    try mkdir(parent)
    let url = parent.appendingPathComponent(".openbf42-" + UUID().uuidString)
    try files.createDirectory(at: url, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
    return url
}
func commit(_ from: URL, _ to: URL) throws {
    if renamex_np(from.path, to.path, UInt32(RENAME_EXCL)) != 0 {
        throw SetupIssue("Could not install \(to.lastPathComponent). \(String(cString: strerror(errno)))")
    }
}
func digest(_ url: URL) throws -> (String, Int64) {
    let handle = try FileHandle(forReadingFrom: url)
    defer { try? handle.close() }
    var hash = SHA256(), count: Int64 = 0
    while let chunk = try handle.read(upToCount: 1024 * 1024), !chunk.isEmpty {
        hash.update(data: chunk)
        count += Int64(chunk.count)
    }
    return (hash.finalize().map { String(format: "%02x", $0) }.joined(), count)
}
func process(_ path: String, _ args: [String]) throws -> Data {
    let task = Process(), output = Pipe()
    task.executableURL = URL(fileURLWithPath: path)
    task.arguments = args
    if args.first == "--verify-install-data" {
        var env = ProcessInfo.processInfo.environment
        env.removeValue(forKey: "OPENBF42_RETAIL_EXECUTABLE")
        task.environment = env
    }
    task.standardOutput = output
    task.standardError = output
    task.standardInput = FileHandle.nullDevice
    try task.run()
    let result = output.fileHandleForReading.readDataToEndOfFile()
    task.waitUntilExit()
    guard task.terminationStatus == 0 else {
        let detail = String(decoding: result.suffix(1400), as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
        throw SetupIssue("\(URL(fileURLWithPath: path).lastPathComponent) could not complete the operation.\n\(detail)")
    }
    return result
}
func includeFile(_ parts: [String]) -> Bool {
    let parts = parts.map { $0.lowercased() }
    guard let name = parts.last, !parts.contains(where: { $0.hasPrefix(".") }) else { return false }
    if let i = parts.firstIndex(of: "profiles"), parts.count > i + 1, parts[i + 1] != "default" { return false }
    if ["savegames","logs","screenshots","__macosx"].contains(name) || name.hasPrefix("cdkey") { return false }
    return !["exe","dll","sys","lnk","app","dylib"].contains((name as NSString).pathExtension)
}
func copyTree(_ src: URL, _ dest: URL, parts: [String] = [], progress: (String) -> Void) throws {
    guard includeFile(parts.isEmpty ? [src.lastPathComponent] : parts) else { return }
    switch try kind(src) {
    case .directory:
        try mkdir(dest)
        for entry in try children(src) {
            try copyTree(entry, dest.appendingPathComponent(entry.lastPathComponent), parts: parts + [entry.lastPathComponent], progress: progress)
        }
    case .regular:
        progress(src.lastPathComponent)
        try files.copyItem(at: src, to: dest)
    default: throw SetupIssue("Unsupported file or link inside the selected content: \(src.lastPathComponent)")
    }
}
private func mountedGameDisc(_ image: URL) throws -> URL? {
    let info = try process("/usr/bin/hdiutil", ["info", "-plist"])
    let list = try PropertyListSerialization.propertyList(from: info, format: nil) as? [String: Any]
    let selected = image.resolvingSymlinksInPath().standardizedFileURL.path
    for record in list?["images"] as? [[String: Any]] ?? [] {
        guard let path = record["image-path"] as? String,
              URL(fileURLWithPath: path).resolvingSymlinksInPath().standardizedFileURL.path == selected else { continue }
        for entity in record["system-entities"] as? [[String: Any]] ?? [] {
            if let mount = entity["mount-point"] as? String {
                let url = URL(fileURLWithPath: mount, isDirectory: true)
                if (try? discover(url)) != nil { return url }
            }
        }
    }
    return nil
}
func withDisc<T>(_ image: URL, perform: (URL) throws -> T) throws -> T {
    // The user or an interrupted setup may already have attached this exact image.
    // Only detach mounts created by this invocation.
    if let existing = try mountedGameDisc(image) { return try perform(existing) }
    let dir = try temp(files.temporaryDirectory), mount = dir.appendingPathComponent("disc")
    defer { _ = rmdir(mount.path); _ = rmdir(dir.path) }
    try mkdir(mount)
    do {
        _ = try process("/usr/bin/hdiutil", ["attach", "-readonly", "-nobrowse", "-noautoopen", "-mountpoint", mount.path, image.path])
    } catch {
        if let existing = try? mountedGameDisc(image) { return try perform(existing) }
        throw error
    }
    let result = Result { try perform(mount) }
    _ = try process("/usr/bin/hdiutil", ["detach", mount.path])
    return try result.get()
}
struct InstallSource {
    let data: URL, base: URL, binary: URL, mac: Bool
}
func discover(_ selection: URL) throws -> InstallSource {
    let selected = selection.standardizedFileURL
    let root = selected.pathExtension.lowercased() == "app" ? selected.deletingLastPathComponent() : selected
    var roots = [root]
    if let nested = child(root, "Battlefield 1942") { roots.append(nested) }
    for folder in roots {
        for data in [child(folder, "Data"), folder].compactMap({ $0 }) {
            guard let mods = child(data, "Mods"), let base = child(mods, "BF1942"), child(base, "init.con") != nil,
                  let archives = child(base, "Archives"), let levelsRoot = child(archives, "bf1942"),
                  let levels = child(levelsRoot, "levels"), child(levels, "Wake.rfa") != nil else { continue }
            for binRoot in [data, folder, data.deletingLastPathComponent()] {
                if let app = child(binRoot, "Battlefield 1942.app") {
                    let bin = app.appendingPathComponent("Contents/MacOS/Battlefield 1942")
                    if (try? kind(bin)) == .regular { return InstallSource(data: data, base: base, binary: bin, mac: true) }
                }
                if let bin = child(binRoot, "BF1942.exe"), (try? kind(bin)) == .regular {
                    return InstallSource(data: data, base: base, binary: bin, mac: false)
                }
            }
        }
    }
    throw SetupIssue("Choose the Mac game disc image or an installed Battlefield 1942 folder containing the original game executable and Mods/BF1942/Archives. Windows setup discs require an installed game folder.")
}
func installGame(_ selected: URL, to target: URL, client: URL, repair: Bool = false, progress: (String) -> Void) throws {
    if !repair && files.fileExists(atPath: target.path) { throw SetupIssue("An installation already exists at \(target.path).") }
    if try kind(selected) == .regular { return try withDisc(selected) { try installGame($0, to: target, client: client, repair: repair, progress: progress) } }
    let source = try discover(selected)
    let stage = try temp(target.deletingLastPathComponent())
    defer { try? files.removeItem(at: stage) }
    let data = stage.appendingPathComponent("Data"), mods = data.appendingPathComponent("Mods")
    try mkdir(mods)
    let sourceMods = source.base.deletingLastPathComponent()
    for name in ["BF1942", "XPack1", "XPack2"] {
        if let mod = child(sourceMods, name) {
            try copyTree(mod, mods.appendingPathComponent(mod.lastPathComponent), progress: progress)
        }
    }
    for name in ["Menu", "Movies", "Music", "lexiconDS.dat", "bfdist.vlu"] {
        if let item = child(source.data, name) { try copyTree(item, data.appendingPathComponent(item.lastPathComponent), progress: progress) }
    }
    let bin = data.appendingPathComponent(source.mac ? "Battlefield 1942.app/Contents/MacOS/Battlefield 1942" : "BF1942.exe")
    try mkdir(bin.deletingLastPathComponent())
    try files.copyItem(at: source.binary, to: bin)
    progress("Checking the installed game data…")
    _ = try process(client.path, ["--verify-install-data", data.path])
    if repair && files.fileExists(atPath: target.path) {
        let backup = target.deletingLastPathComponent().appendingPathComponent("Data-backup-" + UUID().uuidString)
        // Keep the backup outside the transient staging directory, even if an exchange fails.
        try commit(data, backup)
        guard renamex_np(backup.path, target.path, UInt32(RENAME_SWAP)) == 0 else {
            try? files.removeItem(at: backup)
            throw SetupIssue("Could not exchange the game data with its backup.")
        }
    } else {
        try commit(data, target)
    }
}
func validID(_ s: String) -> Bool {
    s.range(of: #"^[A-Za-z0-9][A-Za-z0-9_-]{0,79}$"#, options: .regularExpression) != nil
}
func modDestination(_ data: URL, _ id: String) throws -> URL {
    guard validID(id), !["bf1942", "xpack1", "xpack2"].contains(id.lowercased()),
          let mods = child(data, "Mods"), try kind(mods) == .directory else { throw SetupIssue("Choose a community mod and an installed game.") }
    if child(mods, id) != nil { throw SetupIssue("\(id) is already installed.") }
    return mods.appendingPathComponent(id)
}
func importMod(_ folder: URL, data: URL, progress: (String) -> Void) throws {
    guard try kind(folder) == .directory, let initFile = child(folder, "init.con"), try kind(initFile) == .regular else { throw SetupIssue("Select the unpacked mod folder that directly contains init.con.") }
    let dest = try modDestination(data, folder.lastPathComponent), stage = try files.url(for: .itemReplacementDirectory, in: .userDomainMask, appropriateFor: dest.deletingLastPathComponent(), create: true)
    defer { try? files.removeItem(at: stage) }
    let root = folder.resolvingSymlinksInPath().standardizedFileURL.path + "/"
    guard !stage.resolvingSymlinksInPath().standardizedFileURL.path.hasPrefix(root) else { throw SetupIssue("Select the mod itself, outside the install destination.") }
    try copyTree(folder, stage, progress: progress)
    try commit(stage, dest)
}
