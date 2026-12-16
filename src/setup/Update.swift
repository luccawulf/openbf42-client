// SPDX-License-Identifier: GPL-3.0-or-later
import AppKit

let releasesAPI = URL(string: "https://api.github.com/repos/Toresu45/openbf42-client/releases?per_page=25")!
let releasesURL = "https://github.com/Toresu45/openbf42-client/releases"
struct PublishedAsset: Decodable { let name: String, browser_download_url: String, digest: String?, size: Int64 }
struct Release: Decodable { let tag_name: String, draft: Bool, assets: [PublishedAsset] }
struct ClientUpdate {
    let build: Int, asset: PublishedAsset, url: URL, hash: String
}
func availableUpdate(_ releases: [Release], after current: Int) -> ClientUpdate? {
    var best: ClientUpdate?
    for release in releases where !release.draft {
        guard release.tag_name.range(of: #"^v[0-9]+(\.[0-9]+){2}$"#, options: .regularExpression) != nil else { continue }
        for asset in release.assets {
            let fields = asset.name.components(separatedBy: "-")
            guard fields.count >= 4, let n = Int(fields[2]), n > current else { continue }
            let platformName = "OpenBF42-Client-\(n)-macOS-arm64.zip"
            let legacyName = "OpenBF42-Client-\(n)-arm64.zip"
            guard asset.name == platformName || asset.name == legacyName,
                  n > (best?.build ?? current) || (n == best?.build && best?.asset.name == legacyName && asset.name == platformName),
                  asset.size > 0, asset.size <= 512 << 20,
                  let digest = asset.digest, digest.range(of: #"^sha256:[a-f0-9]{64}$"#, options: .regularExpression) != nil,
                  asset.browser_download_url == "\(releasesURL)/download/\(release.tag_name)/\(asset.name)",
                  let url = URL(string: asset.browser_download_url) else { continue }
            best = ClientUpdate(build: n, asset: asset, url: url, hash: String(digest.dropFirst(7)))
        }
    }
    return best
}
func stageUpdate(_ update: ClientUpdate, app: URL, stage: URL) async throws -> URL {
    let archive = stage.appendingPathComponent("release.zip")
    try await fetch(update.url, to: archive, limit: update.asset.size, githubAssets: true)
    guard try digest(archive) == (update.hash, update.asset.size) else { throw SetupIssue("The update does not match the digest published by the OpenBF42 repository.") }
    let extracted = stage.appendingPathComponent("release")
    try mkdir(extracted)
    _ = try process("/usr/bin/ditto", ["-x", "-k", archive.path, extracted.path])
    let replacement = extracted.appendingPathComponent("OpenBF42 Client.app")
    guard let info = Bundle(url: replacement), let ownID = Bundle(url: app)?.bundleIdentifier,
          info.bundleIdentifier == ownID, info.object(forInfoDictionaryKey: "CFBundleVersion") as? String == String(update.build),
          info.executableURL?.lastPathComponent == "bfview" else { throw SetupIssue("The downloaded client has a different identity or version.") }
    _ = try process("/usr/bin/codesign", ["--verify", "--strict", "--deep", replacement.path])
    return replacement
}
@MainActor func checkUpdates(app: URL, pid: pid_t, manual: Bool) async throws {
    guard let version = Bundle(url: app)?.object(forInfoDictionaryKey: "CFBundleVersion") as? String,
          let current = Int(version) else { throw SetupIssue("Unknown client version.") }
    let releases: [Release]
    do { releases = try await json([Release].self, at: releasesAPI) }
    catch {
        if manual { throw error }
        return // An offline launch goes straight into the game.
    }
    guard let update = availableUpdate(releases, after: current) else {
        if manual { _ = ask("OpenBF42 is up to date", "Installed build \(current).", ["OK"]) }
        return
    }
    guard ask("OpenBF42 build \(update.build) is available", "Download the verified update and restart the client? Your installed game and mods stay in their current folder.", ["Download Update", "Later"]) == 0 else { return }
    let stage: URL
    do { stage = try temp(app.deletingLastPathComponent()) }
    catch {
        if ask("Move OpenBF42 to update it", "Move the app to a writable folder or download the latest build from the release page.", ["Open Releases", "Close"]) == 0 {
            NSWorkspace.shared.open(URL(string: releasesURL)!)
        }
        return
    }
    var keepBackup = false
    defer { if !keepBackup { try? files.removeItem(at: stage) } }
    let progress = OperationWindow("Downloading OpenBF42 build \(update.build)…")
    defer { progress.close() }
    let replacement = try await stageUpdate(update, app: app, stage: stage)
    progress.close()
    guard ask("Restart to finish updating?", "An active round will end when OpenBF42 quits.", ["Restart and Update", "Cancel"]) == 0 else { return }
    if let running = NSRunningApplication(processIdentifier: pid), !running.isTerminated {
        guard running.bundleURL?.resolvingSymlinksInPath() == app.resolvingSymlinksInPath(), running.terminate() else {
            throw SetupIssue("The client could not be closed. Try again after returning to the main menu.")
        }
        for _ in 0..<300 where !running.isTerminated { try await Task.sleep(nanoseconds: 100_000_000) }
        guard running.isTerminated else { throw SetupIssue("The client is still running. The update was cancelled.") }
    }
    do {
        try await replaceAndLaunch(app, with: replacement, expectedBuild: current) { url in
            _ = try await NSWorkspace.shared.openApplication(at: url, configuration: NSWorkspace.OpenConfiguration())
        }
    } catch let error as UpdateBackup {
        keepBackup = true
        throw error
    }
}
