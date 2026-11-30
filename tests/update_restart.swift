// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation

@main enum RestartChecks {
    static func main() async throws {
        let root = try temp(files.temporaryDirectory)
        defer { try? files.removeItem(at: root) }
        let app = root.appendingPathComponent("OpenBF42 Client.app")
        let stage = root.appendingPathComponent("incoming/OpenBF42 Client.app")
        func write(_ version: String, to folder: URL) throws {
            let inside = folder.appendingPathComponent("Contents")
            try mkdir(inside)
            try PropertyListSerialization.data(fromPropertyList: ["CFBundleVersion": version], format: .binary, options: 0)
                .write(to: inside.appendingPathComponent("Info.plist"))
            try Data(version.utf8).write(to: folder.appendingPathComponent("marker"))
        }
        func marker(_ folder: URL) throws -> String { try String(contentsOf: folder.appendingPathComponent("marker"), encoding: .utf8) }
        try write("1", to: app); try write("2", to: stage)
        let data = root.appendingPathComponent("Data")
        try mkdir(data); try Data([42]).write(to: data.appendingPathComponent("preserved"))
        var runs = [String]()
        do {
            try await replaceAndLaunch(app, with: stage, expectedBuild: 1) { url in
                let version = try marker(url); runs.append(version)
                if version == "2" { throw SetupIssue("test launch failure") }
            }
            fatalError("Failed launch should roll back")
        } catch let error as SetupIssue { precondition(error.errorDescription == "test launch failure") }
        let restored = try marker(app)
        precondition(runs == ["2","1"] && restored == "1")
        try await replaceAndLaunch(app, with: stage, expectedBuild: 1) { url in runs.append(try marker(url)) }
        let installed = try marker(app), prior = try marker(stage), preserved = try Data(contentsOf: data.appendingPathComponent("preserved"))
        precondition(installed == "2" && prior == "1" && runs.last == "2" && preserved == Data([42]))
        do {
            try await replaceAndLaunch(app, with: stage, expectedBuild: 1) { _ in fatalError("Downgrade!") }
            fatalError("Stale update installed")
        } catch is SetupIssue {}
        print("Verified atomic app replacement, relaunch, failed-launch rollback, stale-update rejection and data preservation.")
    }
}
