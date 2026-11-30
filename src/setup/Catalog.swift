// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation

struct FetchPolicy: Sendable {
    let host: String, githubAssets: Bool, limit: Int64
    func allows(_ url: URL?) -> Bool {
        guard let url, url.scheme == "https", url.user == nil, url.password == nil,
              let name = url.host?.lowercased(), url.port == nil || url.port == 443 else { return false }
        return name == host || (githubAssets && ["release-assets.githubusercontent.com", "objects.githubusercontent.com"].contains(name))
    }
}
private final class Transfer: NSObject, URLSessionDownloadDelegate, @unchecked Sendable {
    let policy: FetchPolicy, target: URL
    var result: Result<Void, Error>?
    var continuation: CheckedContinuation<Void, Error>?
    init(_ policy: FetchPolicy, _ target: URL) { self.policy = policy; self.target = target }
    func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                    newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
        completionHandler(policy.allows(request.url) ? request : nil)
    }
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didWriteData bytesWritten: Int64,
                    totalBytesWritten: Int64, totalBytesExpectedToWrite: Int64) {
        if totalBytesWritten > policy.limit || totalBytesExpectedToWrite > policy.limit { downloadTask.cancel() }
    }
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {
        result = Result {
            guard let http = downloadTask.response as? HTTPURLResponse, http.statusCode == 200, policy.allows(http.url),
                  let size = try location.resourceValues(forKeys: [.fileSizeKey]).fileSize, size <= policy.limit else {
                throw SetupIssue("The download is unavailable or larger than its published size.")
            }
            try files.moveItem(at: location, to: target)
        }
    }
    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        continuation?.resume(with: error.map { .failure($0) } ?? result ?? .failure(SetupIssue("Download incomplete.")))
        session.finishTasksAndInvalidate()
    }
}
func fetch(_ url: URL, to target: URL, limit: Int64, githubAssets: Bool = false) async throws {
    if url.isFileURL {
        guard try kind(url) == .regular, let size = try url.resourceValues(forKeys: [.fileSizeKey]).fileSize, size <= limit else {
            throw SetupIssue("Invalid or oversized catalog file.")
        }
        try files.copyItem(at: url, to: target)
        return
    }
    let policy = FetchPolicy(host: url.host?.lowercased() ?? "", githubAssets: githubAssets, limit: limit)
    guard policy.allows(url) else { throw SetupIssue("The catalog requires an HTTPS address.") }
    let transfer = Transfer(policy, target)
    let config = URLSessionConfiguration.ephemeral
    config.timeoutIntervalForRequest = 30
    config.httpAdditionalHeaders = ["User-Agent": "OpenBF42-Setup", "Accept-Encoding": "identity"]
    let session = URLSession(configuration: config, delegate: transfer, delegateQueue: nil)
    try await withCheckedThrowingContinuation { continuation in
        transfer.continuation = continuation
        session.downloadTask(with: url).resume()
    }
}
func json<T: Decodable>(_ type: T.Type, at url: URL) async throws -> T {
    let root = try temp(files.temporaryDirectory), file = root.appendingPathComponent("metadata")
    defer { try? files.removeItem(at: root) }
    try await fetch(url, to: file, limit: 8 * 1024 * 1024)
    return try JSONDecoder().decode(type, from: Data(contentsOf: file))
}

struct ModFile: Decodable { let path: String, size: Int64, sha256: String }
struct ModPackage: Decodable {
    let id: String, name: String, requires: [String], files: [ModFile]
}
struct ModCatalog: Decodable {
    let format: Int, mods: [ModPackage]
    func validate() throws {
        guard format == 1, mods.count <= 500 else { throw SetupIssue("Unsupported mod catalog.") }
        var ids = Set<String>()
        for mod in mods {
            guard validID(mod.id), !["bf1942","xpack1","xpack2"].contains(mod.id.lowercased()),
                  ids.insert(mod.id.lowercased()).inserted, !mod.name.isEmpty, mod.name.count <= 160,
                  mod.requires.allSatisfy(validID), mod.files.count <= 50000 else { throw SetupIssue("Invalid mod catalog entry.") }
            var names = Set<String>(), bytes: Int64 = 0
            for file in mod.files {
                let parts = file.path.components(separatedBy: "/")
                guard !parts.isEmpty, parts.allSatisfy({ !$0.isEmpty && !$0.hasPrefix(".") && $0.utf8.count <= 255
                        && $0.rangeOfCharacter(from: CharacterSet.controlCharacters.union(CharacterSet(charactersIn: ":\\%"))) == nil }),
                      includeFile(parts), names.insert(file.path.lowercased()).inserted, file.size >= 0, file.size <= 16 << 30,
                      file.sha256.range(of: #"^[0-9a-f]{64}$"#, options: .regularExpression) != nil else {
                    throw SetupIssue("Invalid catalog file in \(mod.id).")
                }
                bytes += file.size
            }
            guard bytes <= 64 << 30, names.contains("init.con") else { throw SetupIssue("Incomplete or oversized mod \(mod.id).") }
        }
    }
    func order(_ requested: [String], data: URL) throws -> [ModPackage] {
        guard let modsDir = child(data, "Mods") else { throw SetupIssue("Install Battlefield 1942 first.") }
        var done = Set<String>(), visiting = Set<String>(), result: [ModPackage] = []
        func visit(_ name: String) throws {
            let id = name.lowercased()
            if done.contains(id) { return }
            if let found = child(modsDir, name), child(found, "init.con") != nil { return }
            guard visiting.insert(id).inserted else { throw SetupIssue("Circular dependency at \(name).") }
            guard let mod = mods.first(where: { $0.id.lowercased() == id }) else { throw SetupIssue("Missing required mod \(name).") }
            for dep in mod.requires { try visit(dep) }
            visiting.remove(id); done.insert(id); result.append(mod)
        }
        for name in requested { try visit(name) }
        return result
    }
}
func installPackages(_ packages: [ModPackage], from catalog: URL, into data: URL, progress: (String) -> Void) async throws {
    let base = catalog.deletingLastPathComponent().appendingPathComponent("Mods")
    for mod in packages {
        let dest = try modDestination(data, mod.id)
        let stage = try files.url(for: .itemReplacementDirectory, in: .userDomainMask, appropriateFor: dest.deletingLastPathComponent(), create: true)
        defer { try? files.removeItem(at: stage) }
        for (i,file) in mod.files.enumerated() {
            progress("\(mod.name) • \(i + 1) of \(mod.files.count)\n\(file.path)")
            let local = stage.appendingPathComponent(file.path)
            let source = base.appendingPathComponent(mod.id).appendingPathComponent(file.path)
            if source.isFileURL && source.resolvingSymlinksInPath().standardizedFileURL.path != source.standardizedFileURL.path {
                // Both URLs may have a system-level alias (for example /tmp). Compare relative to the resolved catalog root.
                let root = base.resolvingSymlinksInPath().standardizedFileURL
                guard source.resolvingSymlinksInPath().path == root.appendingPathComponent(mod.id).appendingPathComponent(file.path).path else {
                    throw SetupIssue("Link outside the catalog file tree.")
                }
            }
            try mkdir(local.deletingLastPathComponent())
            try await fetch(source, to: local, limit: file.size)
            guard try digest(local) == (file.sha256, file.size) else { throw SetupIssue("File verification failed for \(mod.id)/\(file.path). Retry from the same catalog.") }
        }
        try commit(stage, dest)
    }
}
