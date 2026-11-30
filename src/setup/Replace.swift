// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation
import Darwin

struct UpdateBackup: LocalizedError {
    let location: URL
    var errorDescription: String? { "The updated app could not launch. The previous app is available at \(location.path)." }
}
private func installedBuild(_ app: URL) throws -> Int {
    let bytes = try Data(contentsOf: app.appendingPathComponent("Contents/Info.plist"))
    let info = try PropertyListSerialization.propertyList(from: bytes, format: nil) as? [String: Any]
    guard let text = info?["CFBundleVersion"] as? String, let version = Int(text) else { throw SetupIssue("Unknown installed build.") }
    return version
}
@MainActor func replaceAndLaunch(_ app: URL, with replacement: URL, expectedBuild: Int,
                                 launch: (URL) async throws -> Void) async throws {
    let dir = open(app.deletingLastPathComponent().path, O_RDONLY | O_DIRECTORY | O_CLOEXEC)
    guard dir >= 0 else { throw SetupIssue("Cannot access the app's folder.") }
    defer { close(dir) }
    guard flock(dir, LOCK_EX | LOCK_NB) == 0 else { throw SetupIssue("Another update is finishing in this folder.") }
    guard try installedBuild(app) == expectedBuild, try installedBuild(replacement) > expectedBuild else {
        throw SetupIssue("The installed version changed while the update was downloading. Check for updates again.")
    }
    guard renamex_np(app.path, replacement.path, UInt32(RENAME_SWAP)) == 0 else {
        throw SetupIssue("Could not replace the installed app. \(String(cString: strerror(errno)))")
    }
    do { try await launch(app) }
    catch {
        guard renamex_np(app.path, replacement.path, UInt32(RENAME_SWAP)) == 0 else { throw UpdateBackup(location: replacement) }
        try? await launch(app)
        throw error
    }
}
