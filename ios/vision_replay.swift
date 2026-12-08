// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.0): a BattleView recording as a model battlefield in the room. Since 0.22.2 the map
// is in a mixed immersive space and the window holds the list and the controls.
// Recordings: BattleView by Skandia (play.bfstats.io, sila-skandia/bfstats, MIT), used with his OK.
// The map is built on the device from the game files imported into OpenBF42 (replay_bridge.mm);
// nothing taken from the game ships with the app.
import Foundation
import Metal
import QuartzCore
import RealityKit
import SwiftUI
import UIKit

// MARK: - The recordings list

struct ReplayListing: Decodable, Identifiable, Hashable {
    let slug: String
    let title: String?
    let level: String?
    let mod: String?
    let game: String?
    let durationSeconds: Double?
    let playerCount: Int?
    let recordingUrl: String?
    let uploaderName: String?
    let source: String?   // "client": one player's bf42plus; "server": the whole battlefield (0.22.7)
    var id: String { slug }
}

private struct ReplayListPage: Decodable { let items: [ReplayListing] }

private let replaySite = URL(string: "https://play.bfstats.io")!

// MARK: - State

@MainActor
final class ReplayModel: ObservableObject {
    static let shared = ReplayModel()

    enum Phase: Equatable { case picking, loading(String), playing, failed(String) }
    @Published var phase: Phase = .picking
    @Published var listings: [ReplayListing] = []
    @Published var available: [String: Bool] = [:]   // "mod/level" → the map can be built here
    @Published var listMessage: String? = "Loading recordings…"
    @Published var title = ""
    @Published var duration: Double = 0
    @Published var displayTime: Double = 0           // what the controls show, 10 times a second
    @Published var playing = false
    @Published var speed: Double = 1
    @Published var tickets: (Int32, Int32) = (-1, -1)
    struct FlagName: Identifiable, Hashable { let id: UInt32; let name: String }
    @Published var flagNames: [FlagName] = []  // the round's control points, for the labels above the flags
    struct PlayerName: Identifiable, Hashable { let id: Int32; let name: String }
    @Published var playerNames: [PlayerName] = [] // the round's players, for the labels above soldiers and vehicles
    @Published var showNames = true { didSet { table.showNames = showNames } }
    // 0.22.5: the scoreboard, the battle log, the tags' stats and radio calls, and following a player.
    struct BoardRow: Identifiable, Equatable { let id: Int32; let name: String; let team: Int32; let score: Int32; let kills: Int32; let deaths: Int32 }
    struct TeamLine: Equatable { var players: Int32 = 0, kills: Int32 = 0, deaths: Int32 = 0, captures: Int32 = 0, objectives: Int32 = 0, total: Int32 = 0, flags = 0 }
    struct LogEntry: Identifiable, Equatable { let id: Int; let t: Double; let kind: Int32; let team: Int32; let text: String }
    @Published var boardRows: [BoardRow] = []
    @Published var teamLines: [TeamLine] = [TeamLine(), TeamLine(), TeamLine()]
    @Published var logEntries: [LogEntry] = []
    @Published var modeName = ""
    @Published var panel = 0                 // 0 the scoreboard, 1 the battle log
    @Published var following: Int32? { didSet { table.follow(following); tags.setFollowed(following) } }
    let tags = TagStore()
    // The Look settings (0.22.6): the original look or the app's upgraded visuals, starting from the game's own choices.
    @Published var hdTextures = ReplayModel.setting("replayTextures", game: "iosTextureSet", fallback: 0) == 1 {
        didSet { UserDefaults.standard.set(hdTextures ? 1 : 0, forKey: "replayTextures"); reloadForTextures() }
    }
    @Published var enhancedWater = ReplayModel.setting("replayWater", game: "iosWater", fallback: 0) == 1 {
        didSet { UserDefaults.standard.set(enhancedWater ? 1 : 0, forKey: "replayWater"); table.setWaterEnhanced(enhancedWater) }
    }
    @Published var lightmaps = ReplayModel.setting("replayLightmaps", game: "iosLightmaps", fallback: 1) == 1 {
        didSet { UserDefaults.standard.set(lightmaps ? 1 : 0, forKey: "replayLightmaps"); table.lightmapsEnabled = lightmaps }
    }
    @Published var showModels = ReplayModel.setting("replayModels", game: nil, fallback: 1) == 1 {
        didSet { UserDefaults.standard.set(showModels ? 1 : 0, forKey: "replayModels"); table.showModels = showModels }
    }
    @Published var fog = ReplayModel.setting("replayFog", game: nil, fallback: 0) == 1 { // off by default, as the user asked
        didSet { UserDefaults.standard.set(fog ? 1 : 0, forKey: "replayFog"); table.fogEnabled = fog }
    }
    @Published var effects = ReplayModel.setting("replayEffects", game: nil, fallback: 1) == 1 {
        didSet { UserDefaults.standard.set(effects ? 1 : 0, forKey: "replayEffects"); table.effectsEnabled = effects }
    }
    private var current: ReplayListing?

    init() {
        table.effectsEnabled = effects
        table.lightmapsEnabled = lightmaps
        table.showModels = showModels
        table.fogEnabled = fog
        table.setWaterEnhanced(enhancedWater)
    }

    static func setting(_ key: String, game: String?, fallback: Int) -> Int {
        let defaults = UserDefaults.standard
        if defaults.object(forKey: key) != nil { return defaults.integer(forKey: key) }
        if let game, defaults.object(forKey: game) != nil { return defaults.integer(forKey: game) }
        return fallback
    }

    // New textures mean a new map: rebuild it and carry on from the same moment.
    private func reloadForTextures() {
        guard let current, phase == .playing else { return }
        open(current, resumeAt: time)
    }
    private var lastBoard: Double = -10, lastRadio: Double = -10, lastEffects: Double = 0
    private var boardClock: CFTimeInterval = 0, radioClock: CFTimeInterval = 0 // real time of the last refresh
    private var rowBuffer = [OBRScoreRow](repeating: OBRScoreRow(), count: 256)
    var dismiss: (() -> Void)?

    var time: Double = 0
    private var replay: OpaquePointer?
    private var models: OpaquePointer?             // kept for the animator (0.22.7)
    private var animator: ReplayModelAnimator?
    let table = ReplayTable()
    private var lastShown: Double = -1
    private var listLoaded = false

    func loadList() async {
        if listLoaded { return }
        listLoaded = true
        var all: [ReplayListing] = []
        do {
            for page in 1...3 {
                var parts = URLComponents(url: replaySite.appendingPathComponent("stats/recordings"), resolvingAgainstBaseURL: false)!
                parts.queryItems = [URLQueryItem(name: "sort", value: "recent"), URLQueryItem(name: "page", value: String(page)),
                                    URLQueryItem(name: "pageSize", value: "24")]
                let (data, _) = try await URLSession.shared.data(from: parts.url!)
                let items = try JSONDecoder().decode(ReplayListPage.self, from: data).items
                all += items
                if items.count < 24 { break }
            }
        } catch {
            if all.isEmpty { listMessage = "The recordings could not be loaded: \(error.localizedDescription)"; listLoaded = false; return }
        }
        let wanted = Set(all.map { Self.key($0.mod, $0.level) })
        let found = await Task.detached(priority: .userInitiated) { () -> [String: Bool] in
            var result: [String: Bool] = [:]
            for key in wanted {
                let parts = key.split(separator: "/", maxSplits: 1).map(String.init)
                result[key] = parts.count == 2 && openbf42ReplayMapAvailable(parts[0], parts[1]) == 1
            }
            return result
        }.value
        available = found
        listings = all
        listMessage = all.isEmpty ? "No recordings were found." : nil
    }

    // The listing's level is a name like "gazala"; a path keeps its last part, as the reader does.
    static func key(_ mod: String?, _ level: String?) -> String {
        let name = (level ?? "").split(whereSeparator: { $0 == "/" || $0 == "\\" }).last.map(String.init) ?? ""
        return "\((mod ?? "bf1942").lowercased())/\(name.lowercased())"
    }

    func open(_ listing: ReplayListing, resumeAt: Double = 0) {
        guard let path = listing.recordingUrl, let url = URL(string: path, relativeTo: replaySite) else { return }
        unload()
        let token = loadToken // a load the window closed (or a newer one replaced) stops at its next step
        current = listing
        let hd: Int32 = hdTextures ? 1 : 0
        title = listing.title ?? listing.slug
        phase = .loading("Downloading the recording…")
        let started = Date()
        Task {
            do {
                let cache = try FileManager.default.url(for: .cachesDirectory, in: .userDomainMask, appropriateFor: nil, create: true)
                    .appendingPathComponent("replays", isDirectory: true)
                try FileManager.default.createDirectory(at: cache, withIntermediateDirectories: true)
                let file = cache.appendingPathComponent("\(listing.slug).ndjson")
                if !FileManager.default.fileExists(atPath: file.path) {
                    let (downloaded, response) = try await URLSession.shared.download(from: url)
                    if let http = response as? HTTPURLResponse, http.statusCode != 200 {
                        throw NSError(domain: "Replay", code: http.statusCode, userInfo: [NSLocalizedDescriptionKey: "The server answered \(http.statusCode)"])
                    }
                    try? FileManager.default.removeItem(at: file)
                    try FileManager.default.moveItem(at: downloaded, to: file)
                }
                phase = .loading("Building the map…")
                let loaded = await Task.detached(priority: .userInitiated) { () -> (OpaquePointer?, OpaquePointer?, String, OpaquePointer?, OpaquePointer?) in
                    var error = [CChar](repeating: 0, count: 512)
                    guard let replay = openbf42ReplayOpen(file.path, &error, Int32(error.count)) else {
                        return (nil, nil, String(cString: error), nil, nil)
                    }
                    let mod = String(cString: openbf42ReplayMod(replay)), level = String(cString: openbf42ReplayLevel(replay))
                    guard let map = openbf42ReplayLoadMap(mod, level, 256, hd, &error, Int32(error.count)) else {
                        openbf42ReplayFree(replay)
                        return (nil, nil, String(cString: error), nil, nil)
                    }
                    var info = OBRMapInfo()
                    openbf42ReplayMapInfo(map, &info)
                    openbf42ReplayPrepare(replay, mod, info.worldSize) // the mode's scoring and the radio's words, from the game files
                    // The soldiers' and vehicles' own models (0.22.6), from the level's game files; none is not an error.
                    let mode = ReplayModel.modeDirectory(String(cString: openbf42ReplayMode(replay)))
                    let models = openbf42ReplayLoadModels(mod, level, mode, replay, hd, &error, Int32(error.count))
                    // The game's own effects and projectiles (0.22.7), the mod's own in a mod's round; none is not an error.
                    // 0.22.8: the projectile paths the recording keeps are used where it has them.
                    let effects = openbf42ReplayLoadEffectsFrom(mod, level, mode, replay, file.path, hd, &error, Int32(error.count))
                    return (replay, map, "", models, effects)
                }.value
                guard let replay = loaded.0, let map = loaded.1 else {
                    if loaded.2.hasPrefix("The recording") { try? FileManager.default.removeItem(at: file) } // a bad download is fetched again
                    if token == loadToken { phase = .failed(loaded.2) }
                    return
                }
                let freeLoaded = {
                    if let models = loaded.3 { openbf42ReplayFreeModels(models) }
                    if let effects = loaded.4 { openbf42ReplayFreeEffects(effects) }
                    openbf42ReplayFree(replay)
                }
                guard token == loadToken else { openbf42ReplayFreeMap(map); freeLoaded(); replayLog("[replay] a closed load stops"); return }
                do { try await table.build(map: map) } catch {
                    openbf42ReplayFreeMap(map); openbf42ReplayFree(replay)
                    if let models = loaded.3 { openbf42ReplayFreeModels(models) }
                    if let effects = loaded.4 { openbf42ReplayFreeEffects(effects) }
                    throw error
                }
                if token == loadToken { // 0.22.9: the camera window's ground, sky and far plane, before the map goes
                    await ReplayEyes.shared.prepare(map: map)
                }
                openbf42ReplayFreeMap(map)
                guard token == loadToken else { table.clear(); freeLoaded(); replayLog("[replay] a closed load stops"); return }
                var animator: ReplayModelAnimator?
                if let models = loaded.3 {
                    phase = .loading("Making the soldiers and vehicles…")
                    let prototypes = await ReplayModelPrototypes.build(models)
                    let flagModels = await ReplayFlagModels.build(models) // 0.22.9: the game's own flags, in the models' light
                    // Keep what posing the moving parts needs; the meshes and textures are in RealityKit now (0.22.7).
                    openbf42ReplayModelsReleaseGeometry(models)
                    animator = ReplayModelAnimator(replay: replay, models: models)
                    if token == loadToken { table.setModels(prototypes); table.flagModels = flagModels }
                    if token == loadToken { // the followed player's arms and weapon in first person (0.22.9)
                        phase = .loading("Making the first-person weapons…")
                        ReplayModel.wireViewModel()
                        await ReplayViewModel.shared.prepare(models: models, replay: replay)
                    }
                } else { replayLog("[replay] flags: no models, so the 0.22.8 pole and cloth") }
                var player: ReplayEffectsPlayer?
                var effectsLeft = loaded.4 // what is still the bridge's to free if this load stops
                if let effects = loaded.4, openbf42ReplayEffectCount(effects) == 0 { // read but empty: the stand-ins instead
                    openbf42ReplayFreeEffects(effects); effectsLeft = nil
                    replayLog("[replay] the game's effects came out empty: stand-in effects")
                } else if let effects = loaded.4, token == loadToken {
                    phase = .loading("Making the game's effects…")
                    player = await ReplayEffectsPlayer(effects: effects) // frees them on close()
                    effectsLeft = nil
                    player?.enabled = self.effects
                } else if loaded.4 == nil { replayLog("[replay] the game's effects could not be read: stand-in effects") }
                guard token == loadToken else {
                    player?.close(); animator = nil
                    ReplayViewModel.shared.reset(for: replay) // its rigs read the models: before they go (if they are this load's)
                    if let effects = effectsLeft { openbf42ReplayFreeEffects(effects) }
                    if let models = loaded.3 { openbf42ReplayFreeModels(models) }
                    openbf42ReplayFree(replay)
                    replayLog("[replay] a closed load stops")
                    return
                }
                self.models = loaded.3
                self.animator = animator
                table.animator = animator
                table.effectsPlayer = player
                replayLog(String(format: "[replay] ready in %.1f s", Date().timeIntervalSince(started)))
                self.replay = replay
                duration = openbf42ReplayDuration(replay)
                var all = [OBRFlag](repeating: OBRFlag(), count: 64)
                let flagCount = Int(all.withUnsafeMutableBufferPointer { openbf42ReplayFlags(replay, duration, $0.baseAddress, Int32($0.count)) })
                playerNames = (0..<Int(openbf42ReplayPlayerCount(replay))).compactMap { i in
                    let pid = openbf42ReplayPlayerAt(replay, Int32(i))
                    let name = String(cString: openbf42ReplayPlayerName(replay, pid))
                    return pid < 0 || name.isEmpty ? nil : PlayerName(id: pid, name: name)
                }
                var named = Set<UInt32>() // a restarted round can name a control point twice
                flagNames = all.prefix(flagCount).compactMap { flag in
                    let name = String(cString: openbf42ReplayFlagName(replay, flag.id)).replacingOccurrences(of: "_", with: " ")
                    return name.isEmpty || !named.insert(flag.id).inserted ? nil : FlagName(id: flag.id, name: name)
                }
                modeName = ReplayModel.modeName(String(cString: openbf42ReplayMode(replay)))
                var battle = all.prefix(flagCount).map { SIMD3<Float>($0.x, $0.y, $0.z) }
                if table.startCtf(replay: replay, duration: duration) { battle += table.ctfHomes } // CTF: frame the two bases
                table.frameBattle(points: battle)
                time = min(max(resumeAt, 0), duration); lastShown = -1; displayTime = time; playing = true
                lastBoard = -10; lastRadio = -10; lastEffects = time
                phase = .playing
                ReplaySpace.open()
            } catch {
                if token == loadToken { phase = .failed(error.localizedDescription) }
            }
        }
    }

    // The camera window's weapon hook (0.22.9): the rig hangs from its "viewmodel anchor" under the eye, posed each frame
    // just before the picture is drawn; the window gives its vertical FOV in radians, the rig takes degrees.
    static func wireViewModel() {
        ReplayEyes.viewModelUpdate = { anchor, pid, t, now, fov, visible in
            let weapon = ReplayViewModel.shared
            if weapon.root.parent !== anchor { anchor.addChild(weapon.root) }
            weapon.nearPlane = 0.05 // the near plane of the weapon's own pass (vision_replay_eyes.swift)
            weapon.update(pid: pid, t: t, now: now, worldFov: fov * 180 / .pi, visible: visible)
        }
        ReplayEyes.viewModelReset = { ReplayViewModel.shared.root.removeFromParent() }
    }

    private var loadToken = 0
    func unload() {
        loadToken += 1
        ReplaySpace.close()
        playing = false
        ReplayEyes.shared.enabled = false; ReplayEyes.shared.reset() // closes the first-person window
        table.effectsPlayer?.close(); table.effectsPlayer = nil   // its emitters, flights and the bridge's effects
        table.clear()
        ReplayViewModel.shared.reset()              // the first-person weapons (0.22.9): they read the models
        ReplayMeshLighting.shared.reset()           // the models' shared materials (0.22.8)
        table.animator = nil; animator = nil         // they read the models and the recording: first out
        if let models { openbf42ReplayFreeModels(models) }
        models = nil
        if let replay { openbf42ReplayFree(replay) }
        replay = nil
        duration = 0; time = 0; displayTime = 0; tickets = (-1, -1); flagNames = []; playerNames = []
        boardRows = []; teamLines = [TeamLine(), TeamLine(), TeamLine()]; logEntries = []; modeName = ""; following = nil
        tags.reset()
    }

    func backToList() { unload(); current = nil; phase = .picking }

    func seek(_ t: Double) {
        time = min(max(t, 0), duration); displayTime = time; lastShown = -1
        lastBoard = -10; lastRadio = -10; lastEffects = time // no burst of every effect skipped over
    }

    // The level's folder for the round's mode: "conquest.con" → "conquest" (the bridge tries conquest too).
    nonisolated static func modeDirectory(_ raw: String) -> String {
        var name = raw.lowercased().split(whereSeparator: { $0 == "/" || $0 == "\\" }).last.map(String.init) ?? ""
        if name.hasSuffix(".con") { name.removeLast(4) }
        return name.isEmpty ? "conquest" : name
    }

    static func modeName(_ raw: String) -> String {
        let mode = raw.lowercased()
        if mode.contains("ctf") { return "Capture the Flag" }
        if mode.contains("objective") { return "Objective" }
        if mode.contains("coop") { return "Co-op" }
        if mode.contains("tdm") { return "Team Deathmatch" }
        return "Conquest"
    }

    // The scoreboard, the tags' stats and the battle log, twice a second.
    private func refreshBoard(_ replay: OpaquePointer) {
        lastBoard = time
        var teams = [OBRTeamScore](repeating: OBRTeamScore(), count: 3)
        let count = Int(rowBuffer.withUnsafeMutableBufferPointer { rows in
            teams.withUnsafeMutableBufferPointer { openbf42ReplayScoreboard(replay, time, rows.baseAddress, Int32(rows.count), $0.baseAddress) }
        })
        let names = Dictionary(playerNames.map { ($0.id, $0.name) }, uniquingKeysWith: { first, _ in first })
        var rows: [BoardRow] = [], stats: [Int32: String] = [:], sides: [Int32: Int32] = [:]
        for i in 0..<count {
            let r = rowBuffer[i]
            rows.append(BoardRow(id: r.pid, name: names[r.pid] ?? "Player \(r.pid)", team: r.team, score: r.total, kills: r.kills, deaths: r.deaths))
            stats[r.pid] = "\(r.total) · \(r.kills)/\(r.deaths)"
            sides[r.pid] = r.team
        }
        var lines = teams.map { TeamLine(players: $0.players, kills: $0.kills, deaths: $0.deaths, captures: $0.captures, objectives: $0.objectives, total: $0.total) }
        let held = table.flagsHeld()
        lines[1].flags = held.0; lines[2].flags = held.1
        if rows != boardRows { boardRows = rows }
        if lines != teamLines { teamLines = lines }
        tags.setStats(stats)
        tags.setTeams(sides)
        let n = Int(openbf42ReplayLog(replay, time, 40))
        var entries: [LogEntry] = []
        for i in 0..<n {
            var line = OBRLogLine()
            openbf42ReplayLogLine(replay, Int32(i), &line)
            entries.append(LogEntry(id: i, t: line.t, kind: line.kind, team: line.team, text: String(cString: openbf42ReplayLogText(replay, Int32(i)))))
        }
        if entries != logEntries { logEntries = entries }
    }

    // Who used the radio in the last 3 s: their tag glows and shows the words.
    private func refreshRadio(_ replay: OpaquePointer) {
        lastRadio = time
        var said: [Int32: String] = [:]
        for i in 0..<Int(openbf42ReplayRadioSaid(replay, time, 3)) {
            said[openbf42ReplayRadioSaidPid(replay, Int32(i))] = String(cString: openbf42ReplayRadioSaidText(replay, Int32(i)))
        }
        tags.setRadio(said)
        tags.setCarrying(table.carriers)
    }

    // Every frame, from RealityKit.
    func tick(_ dt: Double) {
        table.ease(dt)
        table.animateWater(dt)
        table.updateFog(now: CACurrentMediaTime())
        ReplayEyes.shared.update() // every frame, paused too, or the first-person window freezes
        guard let replay, phase == .playing else { return }
        if playing {
            time = min(time + dt * speed, duration)
            if time >= duration { playing = false }
        }
        table.updateEffects(replay: replay, from: lastEffects, to: time, playing: playing) // every frame: particles age in real time
        lastEffects = time
        if time == lastShown && !playing { return }
        lastShown = time
        table.show(replay: replay, at: time, shotsSince: playing ? time - 0.3 : time)
        // At most four scoreboards and five radio checks a second of real time, at 16× or while scrubbing too.
        let clock = CACurrentMediaTime()
        if abs(time - lastBoard) >= 0.5 && clock - boardClock >= 0.25 { boardClock = clock; refreshBoard(replay) }
        if abs(time - lastRadio) >= 0.2 && clock - radioClock >= 0.2 { radioClock = clock; refreshRadio(replay) }
        if abs(displayTime - time) >= 0.1 || !playing {
            displayTime = time
            var a: Int32 = -1, b: Int32 = -1
            openbf42ReplayTickets(replay, time, &a, &b)
            if a != tickets.0 || b != tickets.1 { tickets = (a, b) }
        }
    }
}

// MARK: - The model battlefield

@MainActor
final class ReplayTable {
    let stage = Entity()         // fixed in the room: what the gestures measure against
    let root = Entity()          // where the map is in the room; moved by a one-hand drag
    private let pivot = Entity() // turned (turntable, always level) and sized by gestures
    let world = Entity()         // the map in BF metres; scaled to fit (the first-person window clones it)
    private var worldSize: Float = 2048
    private var baseHeight: Float = 0
    private var fitScale: Float = 1
    var yaw: Float = 0, zoom: Float = 1
    private var targetYaw: Float?
    private var moveStart = SIMD3<Float>(0, 0, 0)
    // In the immersive space the origin is the floor where the wearer stood when it opened:
    // the map lies at table height, a little under a metre in front of them.
    static let home = SIMD3<Float>(0, 0.85, -0.9)
    private var labels: [UInt32: Entity] = [:]
    private var labelAnchors: [UInt32: SIMD3<Float>] = [:] // above each flag, in the map's own metres
    // Player names above soldiers and vehicles: where the marker's top is (map metres) and the line in its crew.
    private var playerLabels: [Int32: Entity] = [:]
    private var playerAnchors: [Int32: (SIMD3<Float>, Int)] = [:]
    private var riderBuffer = [OBRRider](repeating: OBRRider(), count: 256)
    // 0.22.5: tapping a marker follows its player; effects; smoke from badly damaged vehicles.
    private var markerPid: [UInt32: Int32] = [:]
    private var followPid: Int32?
    private var focus = SIMD2<Float>(0, 0)            // the map point (its own metres) at the table's centre
    private var focusTarget: SIMD2<Float>?
    private var targetZoom: Float?
    // The view Recenter returns to: the area between the flags filling the table (0.22.5).
    private var homeFocus = SIMD2<Float>(0, 0)
    private var homeZoom: Float = 1
    private var flagTeams: [Int32] = []
    private var effectBuffer = [OBREffect](repeating: OBREffect(), count: 64)
    private var smoke: [UInt32: Entity] = [:]
    private var smokeAt: [UInt32: SIMD3<Float>] = [:]                // in the map's own metres
    private var liveEffects: [(entity: Entity, at: SIMD3<Float>)] = [] // so they move with the map
    var showNames = true { didSet { placeLabels() } }
    private(set) var markers: [UInt32: ModelEntity] = [:]
    var animator: ReplayModelAnimator?               // turns the models' moving parts (0.22.7)
    var flagModels: ReplayFlagModels?                // the game's own flags (0.22.9); nil: 0.22.8's pole and cloth
    private var dressedModels: [UInt32: Entity] = [:] // each marker's model clone
    private var flags: [ModelEntity] = []
    private var shots: [ModelEntity] = []
    private var markerBuffer = [OBRMarker](repeating: OBRMarker(), count: 1024)
    private var flagBuffer = [OBRFlag](repeating: OBRFlag(), count: 64)
    // Capture the Flag (0.22.7): each team's flag icon from the game files (flag_<nation>) over its flag, and who carries one.
    private var ctfActive = false
    private var ctfIcons: [Int32: ModelEntity] = [:]       // team -> an icon under the root, a readable size
    private var ctfAt: [Int32: SIMD3<Float>] = [:]         // team -> where its flag is, in the map's own metres
    private var ctfIconTextures: [Int32: TextureResource] = [:]
    private(set) var carrierImages: [Int32: UIImage] = [:] // team -> the icon the game shows its flag's carrier
    private(set) var carriers: [Int32: Int32] = [:]        // pid -> the team whose flag they carry
    private(set) var ctfHomes: [SIMD3<Float>] = []         // the flags' first places (BF metres), for framing
    private var ctfBuffer = [OBRCtfFlag](repeating: OBRCtfFlag(), count: 8)
    private(set) var riderObject: [Int32: UInt32] = [:] // pid -> the marker they are drawn on
    private var shotBuffer = [OBRShot](repeating: OBRShot(), count: 128)
    private lazy var meshes: [MeshResource] = [
        // Sized near the real thing (0.22.5: the 0.22.3 sizes hid the town on the headset).
        .generateSphere(radius: 4),                                             // soldier
        .generateBox(width: 7, height: 4, depth: 10, cornerRadius: 1),         // ground vehicle
        .generateBox(width: 16, height: 3, depth: 13, cornerRadius: 1),        // aircraft
        .generateBox(width: 12, height: 8, depth: 40, cornerRadius: 3),        // ship
    ]
    private static let teamColours: [UIColor] = [
        UIColor(white: 0.72, alpha: 1),                                         // empty
        UIColor(red: 0.85, green: 0.28, blue: 0.23, alpha: 1),                  // team 1 (Axis)
        UIColor(red: 0.23, green: 0.48, blue: 0.85, alpha: 1),                  // team 2 (Allies)
    ]
    private lazy var materials: [UnlitMaterial] = ReplayTable.teamColours.map { UnlitMaterial(color: $0) }
    private lazy var neutralFlag = UnlitMaterial(color: UIColor(white: 0.95, alpha: 1))
    private lazy var poleMaterial = UnlitMaterial(color: UIColor(white: 0.35, alpha: 1))
    private lazy var shotMaterial = UnlitMaterial(color: UIColor(red: 1, green: 0.85, blue: 0.35, alpha: 1))

    init() {
        stage.addChild(root)
        root.addChild(pivot)
        pivot.addChild(world)
        root.position = ReplayTable.home
    }

    // RGBA pixels to a RealityKit texture; `alpha` keeps the alpha channel (cut-out trees and fences).
    static func texture(_ pixels: UnsafePointer<UInt8>, width: Int, height: Int, alpha: Bool, normal: Bool = false, linear: Bool = false,
                        mipmaps: Bool = true) async throws -> TextureResource {
        let data = Data(bytes: pixels, count: width * height * 4)
        let info = alpha ? CGImageAlphaInfo.last : CGImageAlphaInfo.noneSkipLast
        // A normal map or a light level is data, not a colour.
        let space = normal || linear ? CGColorSpaceCreateDeviceRGB() : CGColorSpace(name: CGColorSpace.sRGB)!
        guard let provider = CGDataProvider(data: data as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                                  space: space, bitmapInfo: CGBitmapInfo(rawValue: info.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else {
            throw NSError(domain: "Replay", code: 2, userInfo: [NSLocalizedDescriptionKey: "A texture could not be made"])
        }
        return try await TextureResource(image: image, options: .init(semantic: normal ? .normal : linear ? .raw : .color,
                                                                      mipmapsMode: mipmaps ? .allocateAndGenerateAll : .none))
    }

    static func repeating(_ texture: TextureResource) -> MaterialParameters.Texture {
        let sampler = MTLSamplerDescriptor()
        sampler.sAddressMode = .repeat; sampler.tAddressMode = .repeat
        sampler.minFilter = .linear; sampler.magFilter = .linear; sampler.mipFilter = .linear
        return MaterialParameters.Texture(texture, sampler: .init(sampler))
    }

    func build(map: OpaquePointer) async throws {
        await loadFlagIcons(map: map)
        var info = OBRMapInfo()
        openbf42ReplayMapInfo(map, &info)
        guard info.side >= 2, info.worldSize > 0 else {
            throw NSError(domain: "Replay", code: 1, userInfo: [NSLocalizedDescriptionKey: "The map is empty"])
        }
        worldSize = info.worldSize
        baseHeight = info.minHeight
        fitScale = 0.9 / worldSize
        var fogR: Float = 1, fogG: Float = 1, fogB: Float = 1
        openbf42ReplayMapFog(map, &fogStart, &fogEnd, &fogR, &fogG, &fogB)
        fogColour = SIMD3(fogR, fogG, fogB)
        let start = openbf42ReplayFootprint()
        buildPeak = start
        try await addGround(map: map)
        if info.waterLevel > info.minHeight { try await addWater(map: map, level: info.waterLevel - baseHeight) }
        try await addStatics(map: map)
        notePeak()
        replayLog("[replay] memory while the map was made: \(start >> 20) MB at the start, peak \(buildPeak >> 20) MB, \(openbf42ReplayFootprint() >> 20) MB now "
            + "(the bridge's pictures let go as RealityKit took them)")

        // Something to point at: a slab under the whole map takes the gestures (a pinch through the
        // ground reaches it), and leaves the markers above it free to be tapped.
        world.components.set(CollisionComponent(shapes: [ShapeResource.generateBox(width: worldSize, height: 10, depth: worldSize)
            .offsetBy(translation: [0, -5, 0])]))
        // Look and pinch only (0.22.6): a hand resting near the table must not move it.
        world.components.set(InputTargetComponent(allowedInputTypes: .indirect))
        resetView()
    }

    // The ground (0.22.8): the bridge's chunks, each a piece of the terrain with its own colour picture at up to the
    // files' own size (0.22.7 squeezed the whole map into one picture of 2048 at most: 1 to 2 m a pixel, blurred on
    // the table up close and in the first-person window), with the level's detail texture laid over it as the game
    // draws it (colour x detail x 2). One entity named "terrain" holds the chunks; the first-person window copies it
    // whole. A chunk whose material or picture is refused still has ground: the colour alone, else the flat green.
    private func addGround(map: OpaquePointer) async throws {
        var info = OBRGroundInfo()
        openbf42ReplayMapGround(map, &info)
        let ground = Entity()
        ground.name = "terrain"
        var fillPixel = ReplayTable.groundFill
        let fill = try? await ReplayTable.texture(&fillPixel, width: 1, height: 1, alpha: false, mipmaps: false)
        var greyPixel: [UInt8] = [128, 128, 128, 255] // no detail: x 2 leaves the colour as it is
        var detail: TextureResource?
        var detailWidth: UInt32 = 0, detailHeight: UInt32 = 0
        if let pixels = openbf42ReplayMapGroundDetail(map, &detailWidth, &detailHeight), detailWidth > 0, detailHeight > 0 {
            detail = try? await ReplayTable.texture(pixels, width: Int(detailWidth), height: Int(detailHeight), alpha: false)
        }
        notePeak()
        openbf42ReplayMapReleaseGroundDetail(map) // RealityKit has its own copy now
        if detail == nil { detail = try? await ReplayTable.texture(&greyPixel, width: 1, height: 1, alpha: false, mipmaps: false) }
        let template = await ReplayLitMaterial.loadGround()
        var fallback: ReplayLitMaterial.Templates? // refused: 0.22.7's look, the colour alone in the buildings' material
        var plain: TextureResource?
        if template == nil {
            fallback = await ReplayLitMaterial.load()
            var plainPixel: [UInt8] = [128, 128, 128, 255]
            plain = try? await ReplayTable.texture(&plainPixel, width: 1, height: 1, alpha: false, mipmaps: false)
        }
        var bytes = 0, pictures = 0, refused = 0
        for c in 0..<Int(info.chunks) {
            var chunk = OBRGroundChunk()
            openbf42ReplayMapGroundChunk(map, Int32(c), &chunk)
            let n = Int(chunk.vertexCount), count = Int(chunk.indexCount)
            guard n > 0, count >= 3, let p = openbf42ReplayMapGroundPositions(map, Int32(c)), let nm = openbf42ReplayMapGroundNormals(map, Int32(c)),
                  let uv = openbf42ReplayMapGroundUVs(map, Int32(c)), let uv1 = openbf42ReplayMapGroundUV1s(map, Int32(c)),
                  let idx = openbf42ReplayMapGroundIndices(map, Int32(c)) else { continue }
            let mesh: MeshResource
            do {
                mesh = try await ReplayTable.mesh(positions: p, normals: nm, uvs: uv, uv1s: uv1, vertexCount: n, indices: idx, indexCount: count)
            } catch {
                replayLog("[replay] ground chunk \(c): no mesh: \(error)")
                continue
            }
            let picture = chunk.width > 1 || chunk.height > 1
            var texture: TextureResource?
            if let pixels = openbf42ReplayMapGroundPixels(map, Int32(c)), chunk.width > 0, chunk.height > 0 {
                texture = try? await ReplayTable.texture(pixels, width: Int(chunk.width), height: Int(chunk.height), alpha: false, mipmaps: picture)
                if texture != nil && picture { bytes += Int(chunk.width) * Int(chunk.height) * 16 / 3; pictures += 1 } // RGBA and mipmaps
            }
            if texture == nil && picture { refused += 1 }
            notePeak()
            openbf42ReplayMapReleaseGroundPixels(map, Int32(c)) // its copy is RealityKit's now (or refused: the flat green)
            let colour = ReplayTable.anisotropic(texture ?? fill)
            let entity: ModelEntity
            if let template, let colour, let detail, let grain = ReplayTable.anisotropic(detail, repeating: true) {
                let material = ReplayLitMaterial.makeGround(template, texture: colour, detail: grain, detailRepeat: info.detailRepeat)
                entity = ModelEntity(mesh: mesh, materials: [material])
                terrainSurface = litSurfaces.count
                litSurfaces.append((entity, material))
            } else if let fallback, let colour, let plain {
                let material = ReplayLitMaterial.make(fallback, texture: colour, lightmap: ReplayTable.clamped(plain), cutRef: nil, twoSided: false)
                entity = ModelEntity(mesh: mesh, materials: [material])
                terrainSurface = litSurfaces.count
                litSurfaces.append((entity, material))
            } else {
                var material = UnlitMaterial()
                if let colour { material.color = .init(tint: .white, texture: colour) }
                else { material.color = .init(tint: UIColor(red: 93 / 255, green: 108 / 255, blue: 74 / 255, alpha: 1)) }
                entity = ModelEntity(mesh: mesh, materials: [material])
            }
            entity.name = picture ? "ground \(chunk.x0),\(chunk.z0)" : "ground fill"
            ground.addChild(entity)
            await Task.yield() // keeps the "Building the map" spinner turning
        }
        guard !ground.children.isEmpty else {
            throw NSError(domain: "Replay", code: 1, userInfo: [NSLocalizedDescriptionKey: "The ground could not be made"])
        }
        world.addChild(ground)
        let metresAPixel = info.cellMetres / Float(max(info.tileSide, 1))
        var line = "[replay] ground on the table: \(ground.children.count) chunks, \(pictures) pictures at \(info.tileSide) px a "
        line += String(format: "%.0f m cell (%.2f m a pixel), ", Double(info.cellMetres), Double(metresAPixel))
        line += "\(bytes >> 20) MB with mipmaps, detail \(detailWidth) px repeating \(Int(info.detailRepeat)) times"
        if refused > 0 { line += ", \(refused) pictures refused (flat green there)" }
        if template == nil { line += ", without the detail (material refused)" }
        replayLog(line)
    }
    static let groundFill: [UInt8] = [93, 108, 74, 255] // the game's colour for a cell with no tile

    // The app's highest memory while the map is made (0.22.8 review), sampled after each picture goes to RealityKit.
    private var buildPeak: UInt64 = 0
    private func notePeak() { buildPeak = max(buildPeak, openbf42ReplayFootprint()) }

    // The ground's pictures held at their edges and the detail repeating, both mipmapped and anisotropic: the ground
    // is seen at a grazing angle in the first-person window. The buildings' textures repeat with it too (0.22.8).
    static func anisotropic(_ texture: TextureResource?, repeating: Bool = false) -> MaterialParameters.Texture? {
        guard let texture else { return nil }
        let sampler = MTLSamplerDescriptor()
        sampler.sAddressMode = repeating ? .repeat : .clampToEdge; sampler.tAddressMode = repeating ? .repeat : .clampToEdge
        sampler.minFilter = .linear; sampler.magFilter = .linear; sampler.mipFilter = .linear
        sampler.maxAnisotropy = 8
        return MaterialParameters.Texture(texture, sampler: .init(sampler))
    }

    // The water (0.22.6), after the app's Enhanced water: the level's deep colour, glossy so the room's
    // light glints on it, and the same 64-wave tile as ripples (a normal map) drifting downwind.
    private var water: ModelEntity?
    private var waterMaterial: PhysicallyBasedMaterial?
    private var waterOriginal: ModelEntity?      // the level's own water texture, as in the game's Original water
    private var waterEnhanced = true
    // The game's own effects and projectiles (0.22.7); the 0.22.5 stand-ins only when they could not be read.
    var effectsPlayer: ReplayEffectsPlayer? { didSet { effectsPlayer?.enabled = effectsEnabled } }
    func updateEffects(replay: OpaquePointer, from t0: Double, to t1: Double, playing: Bool) {
        if let effectsPlayer {
            effectsPlayer.update(replay: replay, t0: t0, t1: t1, playing: playing, root: root, world: world, metres: fitScale * zoom,
                                 place: { self.place($0.x, $0.y, $0.z) })
        } else if playing && t1 > t0 && t1 - t0 < 2 {
            spawnEffects(replay: replay, from: t0, to: t1)
        }
    }
    var effectsEnabled = true {
        didSet {
            effectsPlayer?.enabled = effectsEnabled
            if !effectsEnabled {
                for puff in smoke.values { puff.removeFromParent() }
                for effect in liveEffects { effect.entity.removeFromParent() }
                smoke = [:]; smokeAt = [:]; liveEffects = []
            }
        }
    }
    func setWaterEnhanced(_ on: Bool) {
        waterEnhanced = on
        water?.isEnabled = on
        waterOriginal?.isEnabled = !on
    }

    // A flat sheet over the whole map at the water's height, its texture repeating `repeats` times across.
    private func waterSheet(level: Float, repeats r: Float, material: any RealityKit.Material) throws -> ModelEntity {
        let h = worldSize / 2
        var sheet = MeshDescriptor(name: "water")
        sheet.positions = MeshBuffers.Positions([[-h, 0, -h], [-h, 0, h], [h, 0, h], [h, 0, -h]])
        sheet.normals = MeshBuffers.Normals([[0, 1, 0], [0, 1, 0], [0, 1, 0], [0, 1, 0]])
        sheet.textureCoordinates = MeshBuffers.TextureCoordinates([[0, 0], [0, r], [r, r], [r, 0]])
        sheet.primitives = .triangles([0, 1, 2, 0, 2, 3])
        let entity = ModelEntity(mesh: try MeshResource.generate(from: [sheet]), materials: [material])
        entity.position = [0, level, 0]
        return entity
    }
    private var waterDrift = SIMD2<Float>(0, 0)
    static let waveTileMetres: Float = 31 // the shader's third copy: the ripples that read at table size

    private func addWater(map: OpaquePointer, level: Float) async throws {
        var tile: Float = 32, red: Float = 0.16, green: Float = 0.36, blue: Float = 0.52
        openbf42ReplayMapWaterLook(map, &tile, &red, &green, &blue)
        var material = PhysicallyBasedMaterial()
        material.baseColor = .init(tint: UIColor(red: CGFloat(red), green: CGFloat(green), blue: CGFloat(blue), alpha: 1))
        material.roughness = 0.12
        material.metallic = 0.0
        material.specular = 0.8
        material.clearcoat = 0.6
        material.clearcoatRoughness = 0.05
        var side: UInt32 = 0
        if let normals = openbf42ReplayMapWaterNormals(map, &side), side > 0,
           let texture = try? await ReplayTable.texture(normals, width: Int(side), height: Int(side), alpha: false, normal: true) {
            material.normal = .init(texture: ReplayTable.repeating(texture))
        }
        material.blending = .transparent(opacity: 0.82)
        waterMaterial = material
        // The Original water: the level's own texture, tiled as the game tiles it (tile1 copies every 16 m).
        var original = UnlitMaterial(color: UIColor(red: CGFloat(red), green: CGFloat(green), blue: CGFloat(blue), alpha: 1))
        var width: UInt32 = 0, height: UInt32 = 0
        if let pixels = openbf42ReplayMapWaterTexture(map, &width, &height), width > 0, height > 0,
           let texture = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: false) {
            original.color = .init(tint: UIColor(red: CGFloat(0.5 + red / 2), green: CGFloat(0.5 + green / 2), blue: CGFloat(0.5 + blue / 2), alpha: 1),
                                   texture: ReplayTable.repeating(texture))
        }
        original.blending = .transparent(opacity: 0.7)
        let originalSheet = try waterSheet(level: level, repeats: worldSize * max(tile, 0.01) / 16, material: original)
        world.addChild(originalSheet)
        waterOriginal = originalSheet
        let enhancedSheet = try waterSheet(level: level, repeats: worldSize / ReplayTable.waveTileMetres, material: material)
        world.addChild(enhancedSheet)
        water = enhancedSheet
        setWaterEnhanced(waterEnhanced)
    }

    // The ripples drift downwind at the speed the game's shader gives a 31 m copy (0.35·√size m/s).
    func animateWater(_ dt: Double) {
        guard waterEnhanced, let water, var material = waterMaterial else { return }
        let speed = 0.35 * ReplayTable.waveTileMetres.squareRoot() / ReplayTable.waveTileMetres // tiles a second
        waterDrift.x = (waterDrift.x + Float(dt) * speed).truncatingRemainder(dividingBy: 1)
        waterDrift.y = (waterDrift.y + Float(dt) * speed * 0.3).truncatingRemainder(dividingBy: 1)
        material.textureCoordinateTransform = .init(offset: waterDrift, scale: [1, 1], rotation: 0)
        water.model?.materials = [material]
    }

    // Buildings, bridges, walls and trees: one entity per batch the bridge made (already in table metres).
    private func addStatics(map: OpaquePointer) async throws {
        // The buildings' lightmaps (0.22.7): one atlas of the game's palette colours, read through each vertex's
        // second coordinates (uv1) by the game's own lighting material (vision_replay_material.swift).
        var lightmapSide: UInt32 = 0
        if let pixels = openbf42ReplayMapLightmap(map, &lightmapSide), lightmapSide > 0 {
            // A colour (sRGB), no mipmaps: small ones would blend neighbouring buildings' tiles.
            atlasLight = try? await ReplayTable.texture(pixels, width: Int(lightmapSide), height: Int(lightmapSide), alpha: false, mipmaps: false)
        }
        notePeak()
        openbf42ReplayMapReleaseLightmap(map)
        var plainPixel: [UInt8] = [128, 128, 128, 255] // plain light: the game's "no lightmap", doubled to 1
        plainLight = try? await ReplayTable.texture(&plainPixel, width: 1, height: 1, alpha: false, mipmaps: false)
        litTemplates = await ReplayLitMaterial.load()
        // With the lighting material every part takes it, and no part needs a texture's mask or pixels again: each
        // texture's pixels go as soon as RealityKit has its copy (0.22.8 review). Without it, the unlit fallback keeps them.
        let releasing = litTemplates != nil && plainLight != nil
        // 0.22.8: the bridge keeps each texture at its own size up to 1024 px within the level's budget (it logs which);
        // mipmapped and anisotropic here. Cut-out masks are made only for the unlit fallback, when it needs one.
        let textureCount = Int(openbf42ReplayMapTextureCount(map))
        var textures = [TextureResource?](repeating: nil, count: textureCount)
        var masks: [Int: TextureResource] = [:] // cut-outs for the unlit fallback: RealityKit reads an opacity texture
        var textureBytes = 0, largest = 0
        for i in 0..<textureCount {
            var width: UInt32 = 0, height: UInt32 = 0
            // A texture with cut-outs keeps its alpha: the lit material's Cut variant reads it (0.22.7).
            let alpha = openbf42ReplayMapTextureHasAlpha(map, Int32(i)) != 0
            if let pixels = openbf42ReplayMapTexture(map, Int32(i), &width, &height), width > 0, height > 0 {
                textures[i] = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: alpha)
                if textures[i] != nil { textureBytes += Int(width) * Int(height) * 16 / 3; largest = max(largest, Int(max(width, height))) }
            }
            notePeak() // both copies are alive here: the build's peak
            if releasing { openbf42ReplayMapReleaseTexture(map, Int32(i)) }
        }
        notePeak()
        // Trees the game sways (0.22.8): their own material moves them (refused: they stand still in the plain one).
        // Leaf cards: their material also turns them to the viewer (refused: they sway, or stand, fixed facing +z).
        var swayTemplates: ReplayLitMaterial.Templates?, cardTemplates: ReplayLitMaterial.Templates?
        var swayTried = false, cardTried = false, swayParts = 0, cardParts = 0, cardTriangles = 0
        swaySurfaces = []; swayMoving = false; swayClock = -1
        let statics = Entity()
        statics.name = "statics"
        var triangles = 0
        for b in 0..<Int(openbf42ReplayMapBatchCount(map)) {
            var info = OBRBatchInfo()
            openbf42ReplayMapBatchInfo(map, Int32(b), &info)
            let n = Int(info.vertexCount), count = Int(info.indexCount)
            guard n > 0, count >= 3, let p = openbf42ReplayMapBatchPositions(map, Int32(b)), let nm = openbf42ReplayMapBatchNormals(map, Int32(b)),
                  let uv = openbf42ReplayMapBatchUVs(map, Int32(b)), let idx = openbf42ReplayMapBatchIndices(map, Int32(b)) else { continue }
            let sways = openbf42ReplayMapBatchSways(map, Int32(b)), cards = openbf42ReplayMapBatchCards(map, Int32(b))
            if sways != nil && !swayTried {
                swayTried = true
                swayTemplates = await ReplayLitMaterial.loadSway()
            }
            if cards != nil && !cardTried {
                cardTried = true
                cardTemplates = await ReplayLitMaterial.loadCards()
            }
            guard let mesh = try? await ReplayTable.mesh(positions: p, normals: nm, uvs: uv, uv1s: openbf42ReplayMapBatchUV1s(map, Int32(b)),
                                                         sways: sways, cards: cards, vertexCount: n, indices: idx, indexCount: count) else { continue }
            let texture = info.texture >= 0 && Int(info.texture) < textures.count ? textures[Int(info.texture)] : nil
            // An alpha test with a reference of 0 cuts nothing (the alpha is a reflection mask): only a real
            // cut-out reads the texture's alpha, else the part would look see-through.
            let cuts = info.alphaTest != 0 && info.alphaRef > 0 && texture != nil
            let entity: ModelEntity
            if let templates = litTemplates, let light = (lightmapsEnabled ? atlasLight : nil) ?? plainLight {
                // The game's lighting: texture x lightmap colour x its doubling, unlit, with the map's fog.
                let moving = cards != nil ? cardTemplates ?? swayTemplates : sways != nil ? swayTemplates : nil
                let material = ReplayLitMaterial.make(moving ?? templates, texture: ReplayTable.anisotropic(texture, repeating: true),
                                                      lightmap: ReplayTable.clamped(light), cutRef: cuts ? info.alphaRef : nil,
                                                      twoSided: info.twoSided != 0)
                entity = ModelEntity(mesh: mesh, materials: [material])
                if moving != nil { swaySurfaces.append(litSurfaces.count); swayParts += 1 }
                litSurfaces.append((entity, material))
            } else {
                // Fallback: the texture as it is, unlit (brighter than 0.22.6's lit material).
                var material = UnlitMaterial()
                if let texture { material.color = .init(tint: .white, texture: ReplayTable.repeating(texture)) }
                else { material.color = .init(tint: UIColor(white: 0.6, alpha: 1)) }
                if cuts, info.texture >= 0 {
                    let t = Int(info.texture)
                    if masks[t] == nil {
                        var maskWidth: UInt32 = 0, maskHeight: UInt32 = 0
                        if let pixels = openbf42ReplayMapTextureMask(map, Int32(t), &maskWidth, &maskHeight), maskWidth > 0, maskHeight > 0 {
                            masks[t] = try? await ReplayTable.texture(pixels, width: Int(maskWidth), height: Int(maskHeight), alpha: false)
                        }
                    }
                    if let mask = masks[t] {
                        material.blending = .transparent(opacity: .init(texture: ReplayTable.repeating(mask)))
                        material.opacityThreshold = info.alphaRef
                    }
                }
                entity = ModelEntity(mesh: mesh, materials: [material])
            }
            statics.addChild(entity)
            triangles += count / 3
            if cards != nil { cardParts += 1; cardTriangles += count / 3 }
            await Task.yield() // keeps the "Building the map" spinner turning on big maps
        }
        world.addChild(statics)
        var line = "[replay] buildings on the table: \(statics.children.count) parts (\(swayParts) swaying, \(cardParts) of \(cardTriangles / 2) leaf cards"
        if cardParts > 0 && cardTemplates == nil { line += " standing fixed" }
        line += "), \(triangles) triangles, \(textureCount) textures up to \(largest) px, \(textureBytes >> 20) MB with mipmaps"
        replayLog(line)
    }

    // Trees sway (0.22.8) as the game sways them, within 40 m of its camera: on the table that is the followed player's
    // eye, and only at a zoom where a metre of the map is 2 mm or more (else the sway could not be seen and the trees
    // stand still). Called with the fog every frame; the materials change at most 30 times a second.
    private var swaySurfaces: [Int] = [] // the swaying trees' places in litSurfaces
    private var swayMoving = false
    private var swayClock: Double = -1
    func updateSway(now: Double) {
        guard !swaySurfaces.isEmpty else { return }
        var eye: SIMD3<Float>?
        if let pid = followPid, fitScale * zoom >= 0.002, let key = riderObject[pid], let marker = markers[key] {
            eye = marker.position + [0, 1.65, 0]
        }
        guard let eye else {
            guard swayMoving else { return }
            swayMoving = false
            for i in swaySurfaces where i < litSurfaces.count {
                ReplayLitMaterial.setSway(&litSurfaces[i].material, time: 0, centre: [0, -100000, 0], amount: 0)
                litSurfaces[i].entity.model?.materials = [litSurfaces[i].material]
            }
            return
        }
        guard now - swayClock >= 1.0 / 30.0 - 0.002 else { return }
        swayClock = now
        swayMoving = true
        let time = ReplayLitMaterial.swayTime(now)
        for i in swaySurfaces where i < litSurfaces.count {
            ReplayLitMaterial.setSway(&litSurfaces[i].material, time: time, centre: eye, amount: 1)
            litSurfaces[i].entity.model?.materials = [litSurfaces[i].material]
        }
    }

    // The soldiers' and vehicles' own models (0.22.6): one prototype per model key, cloned per marker.
    private var prototypes: [Entity?] = []
    private var prototypeHeights: [Float] = []
    private(set) var markerModel: [UInt32: Int] = [:] // which prototype a marker shows (-1 none); the camera window reads it (0.22.9)
    var showModels = true { didSet { markerModel = [:] } } // the next frame re-dresses every marker
    func setModels(_ models: [Entity?]) {
        prototypes = models
        prototypeHeights = models.map { $0.map { max($0.visualBounds(relativeTo: nil).max.y, 1) } ?? 0 }
        markerModel = [:]
    }

    // The surfaces drawn with the game's lighting (buildings and terrain), for the Lightmaps and Fog switches.
    private var litTemplates: ReplayLitMaterial.Templates?
    private var atlasLight: TextureResource?, plainLight: TextureResource?
    private var litSurfaces: [(entity: ModelEntity, material: ShaderGraphMaterial)] = []
    // The last of the ground's chunks in litSurfaces (0.22.8: they come first): the ground never takes the building lightmap.
    private var terrainSurface = -1
    var lightmapsEnabled = true {
        didSet {
            guard let plainLight else { return }
            let light = ReplayTable.clamped((lightmapsEnabled ? atlasLight : nil) ?? plainLight)
            for i in litSurfaces.indices where i > terrainSurface {
                try? litSurfaces[i].material.setParameter(name: "Lightmap", value: .texture(light))
                litSurfaces[i].entity.model?.materials = [litSurfaces[i].material]
            }
        }
    }
    // The map's fog (0.22.7), as in the game: from its start to its end distance, in its colour, seen from the
    // followed player or else the table's centre. Off by default.
    var fogEnabled = false { didSet { fogClock = -1; fogOffApplied = false } }
    private var fogOffApplied = false // fog off is set once, not five times a second
    private var fogStart: Float = 75, fogEnd: Float = 500, fogColour = SIMD3<Float>(1, 1, 1)
    private var fogClock: Double = -1
    func updateFog(now: Double) {
        updateSway(now: now) // 0.22.8: the swaying trees ride on the fog's per-frame call
        flagModels?.animate(now: now) // 0.22.9: and the flags wave, in real time
        ReplayMeshLighting.shared.flush(now: now, in: world) // and the models' sun and fog, a few times a second at most
        guard !litSurfaces.isEmpty, fogClock < 0 || now - fogClock > 0.2 else { return }
        if !fogEnabled && fogOffApplied { return }
        fogOffApplied = !fogEnabled
        fogClock = now
        let focusPoint = SIMD3<Float>(focus.x, 0, focus.y)
        let centre = world.convert(position: focusPoint, to: nil) // the room's coordinates, as the material's world position
        let metresPerUnit = 1 / max(fitScale * zoom, 1e-6)
        ReplayMeshLighting.shared.setFog(amount: fogEnabled ? 1 : 0, centre: centre, metresPerUnit: metresPerUnit, // the models too (0.22.8)
                                         start: fogStart, end: fogEnd, colour: fogColour, in: world)
        for i in litSurfaces.indices {
            ReplayLitMaterial.setFog(&litSurfaces[i].material, amount: fogEnabled ? 1 : 0, centre: centre, metresPerUnit: metresPerUnit,
                                     start: fogStart, end: fogEnd, colour: fogColour)
            litSurfaces[i].entity.model?.materials = [litSurfaces[i].material]
        }
    }
    static func clamped(_ texture: TextureResource) -> MaterialParameters.Texture {
        let sampler = MTLSamplerDescriptor()
        sampler.sAddressMode = .clampToEdge; sampler.tAddressMode = .clampToEdge
        sampler.minFilter = .linear; sampler.magFilter = .linear
        return MaterialParameters.Texture(texture, sampler: .init(sampler))
    }

    // A mesh with a second set of texture coordinates (uv1) for the lightmap, which MeshDescriptor cannot
    // carry. Positions, normals in table metres; the game's v runs down the image, RealityKit's up.
    // sways (0.22.8): a swaying tree's 8 floats a vertex, carried in uv2 and uv3 (four floats each, as RealityKit keeps
    // uv2..uv7: 0.22.9) for the swaying material, the bounds grown by the furthest a vertex sways so RealityKit never culls
    // a tree that leans into view. cards: a leaf card's corner offsets in uv4's x and y (with uv2 and uv3, zero when there
    // is no sway), the bounds grown by twice the card's reach.
    static func mesh(positions p: UnsafePointer<Float>, normals nm: UnsafePointer<Float>, uvs uv: UnsafePointer<Float>, uv1s: UnsafePointer<Float>?,
                     sways: UnsafePointer<Float>? = nil, cards: UnsafePointer<Float>? = nil, vertexCount n: Int,
                     indices: UnsafePointer<UInt32>, indexCount: Int) async throws -> MeshResource {
        var attributes: [LowLevelMesh.Attribute] = [
            .init(semantic: .position, format: .float3, offset: 0),
            .init(semantic: .normal, format: .float3, offset: 12),
            .init(semantic: .uv0, format: .float2, offset: 24),
            .init(semantic: .uv1, format: .float2, offset: 32),
        ]
        if sways != nil || cards != nil {
            attributes += [.init(semantic: .uv2, format: .float4, offset: 40), .init(semantic: .uv3, format: .float4, offset: 56)]
        }
        if cards != nil { attributes.append(.init(semantic: .uv4, format: .float4, offset: 72)) }
        let floats = cards != nil ? 22 : sways != nil ? 18 : 10
        let descriptor = LowLevelMesh.Descriptor(vertexCapacity: n, vertexAttributes: attributes,
                                                 vertexLayouts: [.init(bufferIndex: 0, bufferStride: floats * 4)], indexCapacity: indexCount, indexType: .uint32)
        let mesh = try LowLevelMesh(descriptor: descriptor)
        var low = SIMD3<Float>(repeating: .infinity), high = SIMD3<Float>(repeating: -.infinity)
        var reach: Float = 0, cardReach: Float = 0
        mesh.withUnsafeMutableBytes(bufferIndex: 0) { raw in
            let out = raw.bindMemory(to: Float.self)
            for v in 0..<n {
                let o = v * floats
                let point = SIMD3<Float>(p[3 * v], p[3 * v + 1], p[3 * v + 2])
                low = simd_min(low, point); high = simd_max(high, point)
                out[o] = point.x; out[o + 1] = point.y; out[o + 2] = point.z
                out[o + 3] = nm[3 * v]; out[o + 4] = nm[3 * v + 1]; out[o + 5] = nm[3 * v + 2]
                out[o + 6] = uv[2 * v]; out[o + 7] = 1 - uv[2 * v + 1]
                out[o + 8] = uv1s?[2 * v] ?? 0.005; out[o + 9] = 1 - (uv1s?[2 * v + 1] ?? 0.005)
                if let sways {
                    for k in 0..<8 { out[o + 10 + k] = sways[8 * v + k] }
                    reach = max(reach, simd_length(SIMD3<Float>(sways[8 * v], sways[8 * v + 1], sways[8 * v + 2])))
                } else if floats > 10 {
                    for k in 0..<8 { out[o + 10 + k] = 0 }
                }
                if let cards {
                    out[o + 18] = cards[2 * v]; out[o + 19] = cards[2 * v + 1]; out[o + 20] = 0; out[o + 21] = 0
                    cardReach = max(cardReach, 2 * simd_length(SIMD2<Float>(cards[2 * v], cards[2 * v + 1])))
                }
            }
        }
        reach += cardReach
        low -= SIMD3<Float>(repeating: reach); high += SIMD3<Float>(repeating: reach)
        mesh.withUnsafeMutableIndices { raw in
            let out = raw.bindMemory(to: UInt32.self)
            for i in 0..<indexCount { out[i] = indices[i] }
        }
        mesh.parts.replaceAll([LowLevelMesh.Part(indexCount: indexCount, topology: .triangle, bounds: BoundingBox(min: low, max: high))])
        return try await MeshResource(from: mesh)
    }

    func clearHome() { homeFocus = .zero; homeZoom = 1 }

    func clear() {
        for child in Array(world.children) { child.removeFromParent() }
        world.components.remove(CollisionComponent.self)
        for label in labels.values { label.removeFromParent() }
        for label in playerLabels.values { label.removeFromParent() }
        for puff in smoke.values { puff.removeFromParent() }
        markers = [:]; flags = []; shots = []; labels = [:]; labelAnchors = [:]; playerLabels = [:]; playerAnchors = [:]
        for effect in liveEffects { effect.entity.removeFromParent() }
        markerPid = [:]; smoke = [:]; smokeAt = [:]; liveEffects = []; flagTeams = []; water = nil; waterMaterial = nil; waterOriginal = nil
        litSurfaces = []; terrainSurface = -1; atlasLight = nil; fogClock = -1; fogOffApplied = false; spectators = [:]
        for icon in ctfIcons.values { icon.removeFromParent() }
        ctfActive = false; ctfIcons = [:]; ctfAt = [:]; ctfIconTextures = [:]; carrierImages = [:]; carriers = [:]; ctfHomes = []; riderObject = [:]
        prototypes = []; prototypeHeights = []; markerModel = [:]; dressedModels = [:]; followPid = nil; focus = .zero; focusTarget = nil; targetZoom = nil
        flagModels?.clear(); flagModels = nil // 0.22.9: before the models (which own the bridge's flags) are freed
        clearHome()
    }

    var gestureTarget: Entity { world }

    // Back in front of the wearer, facing them as it first did, at its first size.
    func resetView() {
        root.position = ReplayTable.home; yaw = 0; zoom = homeZoom; targetYaw = nil
        focus = homeFocus; focusTarget = nil; targetZoom = nil; followPid = nil
        applyView()
    }

    // Frames the battle: the box around the control points (BF metres), with room around it, fills the
    // table. Maps whose flags spread over the whole map stay as they are.
    func frameBattle(points: [SIMD3<Float>]) {
        homeFocus = .zero; homeZoom = 1
        if points.count >= 2 {
            let local = points.map { place($0.x, $0.y, $0.z) }
            let low = local.reduce(SIMD3<Float>(repeating: .infinity)) { simd_min($0, $1) }
            let high = local.reduce(SIMD3<Float>(repeating: -.infinity)) { simd_max($0, $1) }
            let extent = max(high.x - low.x, high.z - low.z) + 250 // 125 m around the outermost flags
            homeZoom = min(max(worldSize / max(extent, 1), 1), 2.5)
            homeFocus = SIMD2((low.x + high.x) / 2, (low.z + high.z) / 2)
            // Keep the map's near edge in front of the wearer: the table's centre starts 0.9 m away.
            let reach: Float = 0.65
            let nearSpan = (worldSize / 2 - homeFocus.y) * fitScale
            if nearSpan * homeZoom > reach { homeZoom = max(1, reach / max(nearSpan, 1e-6)) }
            if nearSpan * homeZoom > reach { homeFocus.y = worldSize / 2 - reach / (fitScale * homeZoom) }
        }
        resetView()
    }

    // Following a player: the map grows to 4× and slides so they stay at the table's centre.
    func follow(_ pid: Int32?) {
        followPid = pid
        if let pid {
            targetZoom = max(zoom, min(4, lifeSize))
            if let anchor = playerAnchors[pid] { focusTarget = SIMD2(anchor.0.x, anchor.0.z) } // also while paused
        } else { focusTarget = nil; targetZoom = nil }
    }
    // The player shown on a tapped marker (the first of its crew).
    func markerPlayer(_ entity: Entity) -> Int32? {
        for (key, marker) in markers where marker === entity { return markerPid[key] }
        return nil
    }
    // Life size (0.22.7): one map metre is one metre in the room; the followed player then stands about a metre away.
    var lifeSize: Float { max(1 / max(fitScale, 1e-6), 1) }
    func zoom(by factor: Float) {
        targetZoom = min(max((targetZoom ?? zoom) * factor, 0.3), lifeSize)
    }
    func zoomToLifeSize() { targetZoom = lifeSize / 3 } // about 3 m (10 ft) from the player at the table's centre

    func flagsHeld() -> (Int, Int) { (flagTeams.filter { $0 == 1 }.count, flagTeams.filter { $0 == 2 }.count) }

    func applyView() {
        pivot.orientation = simd_quatf(angle: yaw, axis: [0, 1, 0]) // turntable only: the map stays level
        pivot.scale = SIMD3(repeating: zoom)
        world.scale = SIMD3(repeating: fitScale)
        world.position = SIMD3(-focus.x * fitScale, 0, -focus.y * fitScale)
        ReplayMeshLighting.shared.follow(world) // 0.22.8: the models' sun turns with the map
        placeLabels()
    }

    // Labels hang under the unscaled root so they keep a readable size; they follow the map when it turns or grows.
    private func placeLabels() {
        for (id, label) in labels {
            if let anchor = labelAnchors[id] {
                label.isEnabled = true
                label.position = world.convert(position: anchor, to: root)
            } else {
                label.isEnabled = false
            }
        }
        // Effects and smoke stay on their spot of the map when it turns, grows or follows someone.
        for effect in liveEffects { effect.entity.position = world.convert(position: effect.at, to: root) }
        for (key, puff) in smoke { if let at = smokeAt[key] { puff.position = world.convert(position: at, to: root) } }
        effectsPlayer?.relayout(root: root, world: world)
        for (team, icon) in ctfIcons {
            if let at = ctfAt[team] { icon.isEnabled = true; icon.position = world.convert(position: at, to: root) + [0, 0.016, 0] }
            else { icon.isEnabled = false }
        }
        for (pid, label) in playerLabels {
            if showNames, let anchor = playerAnchors[pid] {
                label.isEnabled = true
                label.position = world.convert(position: anchor.0, to: root) + [0, 0.012 + 0.014 * Float(anchor.1), 0] // a crew stacks upward
            } else {
                label.isEnabled = false
            }
        }
    }

    func attachPlayerLabel(_ pid: Int32, _ entity: Entity) {
        guard playerLabels[pid] !== entity else { return }
        playerLabels[pid]?.removeFromParent()
        entity.components.set(BillboardComponent())
        root.addChild(entity)
        playerLabels[pid] = entity
        placeLabels()
    }

    func beginMove() { moveStart = root.position }
    func move(by offset: SIMD3<Float>) { root.position = moveStart + offset }

    // The side of the map to face the wearer: the map's south edge (BF z 0) faces them at yaw 0.
    enum Side { case south, west, north, east }
    func face(_ side: Side) {
        switch side {
        case .south: targetYaw = 0
        case .west: targetYaw = .pi / 2
        case .north: targetYaw = .pi
        case .east: targetYaw = -.pi / 2
        }
    }
    // Eases the turntable to the chosen side over about 0.4 s.
    func ease(_ dt: Double) {
        var changed = false
        if let target = targetYaw {
            var delta = (target - yaw).truncatingRemainder(dividingBy: 2 * .pi)
            if delta > .pi { delta -= 2 * .pi } else if delta < -.pi { delta += 2 * .pi }
            if abs(delta) < 0.002 { yaw = target; targetYaw = nil } else { yaw += delta * min(1, Float(dt) * 10) }
            changed = true
        }
        let k = min(1, Float(dt) * 4) // following glides rather than jumps
        if let target = targetZoom {
            if abs(target - zoom) < 0.01 { zoom = target; targetZoom = nil } else { zoom += (target - zoom) * k }
            changed = true
        }
        if let target = focusTarget {
            let delta = target - focus
            if simd_length(delta) < 0.5 { focus = target } else { focus += delta * k }
            changed = true
        }
        if changed { applyView() }
    }

    // A control point's name above its flag, always turned to the wearer (a RealityView attachment).
    func attachLabel(_ id: UInt32, _ entity: Entity) {
        guard labels[id] !== entity else { return }
        labels[id]?.removeFromParent()
        entity.components.set(BillboardComponent())
        root.addChild(entity)
        labels[id] = entity
        placeLabels()
    }

    func place(_ x: Float, _ y: Float, _ z: Float) -> SIMD3<Float> { [x - worldSize / 2, y - baseHeight, -(z - worldSize / 2)] }

    // MARK: Capture the Flag (0.22.7)

    // The flag icons as the game's map and HUD draw them, from the level's game files (read while the map is built).
    private func loadFlagIcons(map: OpaquePointer) async {
        for team: Int32 in [1, 2] {
            var w: UInt32 = 0, h: UInt32 = 0
            if let px = openbf42ReplayMapFlagIcon(map, team, 0, &w, &h), w > 0, h > 0 {
                ctfIconTextures[team] = try? await ReplayTable.texture(px, width: Int(w), height: Int(h), alpha: true, mipmaps: false)
            }
            w = 0; h = 0
            if let px = openbf42ReplayMapFlagIcon(map, team, 1, &w, &h), w > 0, h > 0 {
                carrierImages[team] = ReplayTable.image(px, width: Int(w), height: Int(h))
            }
        }
        if !ctfIconTextures.isEmpty { replayLog("[replay] flag icons for \(ctfIconTextures.count) teams") }
    }

    static func image(_ pixels: UnsafePointer<UInt8>, width: Int, height: Int) -> UIImage? {
        let data = Data(bytes: pixels, count: width * height * 4)
        guard let provider = CGDataProvider(data: data as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                                  space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else { return nil }
        return UIImage(cgImage: image)
    }

    // A CTF round: the flags' homes for framing; false for every other mode.
    func startCtf(replay: OpaquePointer, duration: Double) -> Bool {
        ctfActive = openbf42ReplayCtfActive(replay) != 0
        guard ctfActive else { return false }
        var homes: [Int32: SIMD3<Float>] = [:]
        for t in stride(from: 0.0, through: duration, by: max(duration / 20, 1)) where homes.count < 2 {
            let n = Int(ctfBuffer.withUnsafeMutableBufferPointer { openbf42ReplayCtfFlags(replay, t, $0.baseAddress, Int32($0.count)) })
            for i in 0..<n where ctfBuffer[i].state == 0 && ctfBuffer[i].placed != 0 && homes[ctfBuffer[i].team] == nil {
                homes[ctfBuffer[i].team] = SIMD3(ctfBuffer[i].x, ctfBuffer[i].y, ctfBuffer[i].z)
            }
        }
        ctfHomes = Array(homes.values)
        replayLog("[replay] Capture the Flag: \(homes.count) flag homes")
        return true
    }

    private func ctfIcon(_ team: Int32) -> ModelEntity {
        if let icon = ctfIcons[team] { return icon }
        let icon: ModelEntity
        if let texture = ctfIconTextures[team] {
            var material = UnlitMaterial()
            material.color = .init(tint: .white, texture: .init(texture))
            material.blending = .transparent(opacity: .init(floatLiteral: 1))
            material.opacityThreshold = 0.05
            icon = ModelEntity(mesh: .generatePlane(width: 0.024, height: 0.024), materials: [material])
        } else { // no icon in the game files: a small cloth in the team's colour
            icon = ModelEntity(mesh: .generatePlane(width: 0.02, height: 0.013), materials: [materials[Int(min(max(team, 0), 2))]])
        }
        icon.components.set(BillboardComponent())
        root.addChild(icon)
        ctfIcons[team] = icon
        return icon
    }

    // Each flag where it is: at home, where it was dropped, or over its carrier (whose tag shows it too).
    private func showCtf(replay: OpaquePointer, at t: Double) {
        let n = Int(ctfBuffer.withUnsafeMutableBufferPointer { openbf42ReplayCtfFlags(replay, t, $0.baseAddress, Int32($0.count)) })
        var at: [Int32: SIMD3<Float>] = [:], carrying: [Int32: Int32] = [:]
        for i in 0..<n {
            let f = ctfBuffer[i]
            if f.state == 1 { carrying[f.carrier] = f.team }
            if f.placed != 0 {
                at[f.team] = place(f.x, f.y, f.z) + [0, 2, 0]
            } else if f.state == 1, !showNames || playerAnchors[f.carrier] == nil,
                      let object = riderObject[f.carrier], let marker = markers[object] {
                at[f.team] = marker.position + [0, 2.6, 0] // the game hangs it 2.6 m over the carrier
            }
        }
        for team in at.keys { _ = ctfIcon(team) }
        ctfAt = at
        if carrying != carriers { carriers = carrying }
    }

    // MARK: Effects (0.22.5), sized in table metres: `metres` is one BF metre on the table now.

    // Explosions where grenades, mines, charges and shells go off, a bigger one for a destroyed vehicle,
    // and smoke from a cannon's muzzle. Each lives under the room-fixed root for a few seconds.
    func spawnEffects(replay: OpaquePointer, from t0: Double, to t1: Double) {
        guard effectsEnabled else { return }
        let n = Int(effectBuffer.withUnsafeMutableBufferPointer { openbf42ReplayEffects(replay, t0, t1, $0.baseAddress, Int32($0.count)) })
        let metres = fitScale * zoom
        for i in 0..<n {
            let e = effectBuffer[i]
            let local = place(e.x, e.y, e.z)
            guard abs(local.x) <= worldSize / 2, abs(local.z) <= worldSize / 2 else { continue } // off the map
            let effect = Entity()
            effect.position = world.convert(position: local, to: root)
            switch e.kind {
            case 0: effect.components.set(ReplayTable.explosion(metres: metres, big: false))
            case 1: effect.components.set(ReplayTable.explosion(metres: metres, big: true))
            default:
                var direction = world.convert(direction: SIMD3<Float>(e.dx, e.dy, -e.dz), to: root)
                if simd_length(direction) < 1e-6 { direction = [0, 1, 0] }
                effect.components.set(ReplayTable.muzzle(metres: metres, direction: simd_normalize(direction)))
            }
            root.addChild(effect)
            liveEffects.append((entity: effect, at: local))
            Task { @MainActor [weak self] in
                try? await Task.sleep(nanoseconds: 3_500_000_000)
                effect.removeFromParent()
                self?.liveEffects.removeAll { $0.entity === effect }
            }
        }
    }

    static func explosion(metres: Float, big: Bool) -> ParticleEmitterComponent {
        let r = (big ? 5 : 2) * metres // true scale (0.22.6): a grenade's blast about 4 m across, a vehicle's about 10 m
        var c = ParticleEmitterComponent()
        c.emitterShape = .sphere
        c.birthLocation = .volume
        c.birthDirection = .normal
        c.emitterShapeSize = SIMD3(repeating: r * 0.3)
        c.speed = r * 1.6
        c.speedVariation = r * 0.6
        c.timing = .once(warmUp: nil, emit: .init(duration: 0.12))
        c.mainEmitter.birthRate = big ? 1800 : 900
        c.mainEmitter.lifeSpan = big ? 1.8 : 1.0
        c.mainEmitter.lifeSpanVariation = 0.3
        c.mainEmitter.size = r * 0.32
        c.mainEmitter.sizeVariation = r * 0.1
        c.mainEmitter.sizeMultiplierAtEndOfLifespan = 2.6
        c.mainEmitter.dampingFactor = 4
        c.mainEmitter.acceleration = [0, r * 0.9, 0] // the smoke rises
        c.mainEmitter.color = .evolving(start: .single(UIColor(red: 1, green: 0.62, blue: 0.18, alpha: 1)),
                                        end: .single(UIColor(white: 0.32, alpha: 0.7)))
        c.mainEmitter.opacityCurve = .quickFadeInOut
        c.mainEmitter.blendMode = .alpha
        c.mainEmitter.isLightingEnabled = false
        return c
    }

    static func muzzle(metres: Float, direction: SIMD3<Float>) -> ParticleEmitterComponent {
        let r = 1 * metres // true scale: a puff about 2 m long
        var c = ParticleEmitterComponent()
        c.emitterShape = .point
        c.birthDirection = .local
        c.emissionDirection = direction
        c.speed = r * 2.2
        c.speedVariation = r * 0.6
        c.timing = .once(warmUp: nil, emit: .init(duration: 0.1))
        c.mainEmitter.birthRate = 500
        c.mainEmitter.spreadingAngle = 0.35
        c.mainEmitter.lifeSpan = 1.2
        c.mainEmitter.lifeSpanVariation = 0.3
        c.mainEmitter.size = r * 0.35
        c.mainEmitter.sizeMultiplierAtEndOfLifespan = 3
        c.mainEmitter.dampingFactor = 5
        c.mainEmitter.acceleration = [0, r * 0.4, 0]
        c.mainEmitter.color = .evolving(start: .single(UIColor(red: 1, green: 0.9, blue: 0.6, alpha: 1)),
                                        end: .single(UIColor(white: 0.75, alpha: 0.55)))
        c.mainEmitter.opacityCurve = .quickFadeInOut
        c.mainEmitter.blendMode = .alpha
        c.mainEmitter.isLightingEnabled = false
        return c
    }

    static func smokeTrail(metres: Float) -> ParticleEmitterComponent {
        let r = 1.5 * metres // true scale: a column of smoke a few metres wide
        var c = ParticleEmitterComponent()
        c.emitterShape = .sphere
        c.birthLocation = .volume
        c.emitterShapeSize = SIMD3(repeating: r * 0.3)
        c.speed = r * 0.4
        c.mainEmitter.birthRate = 30
        c.mainEmitter.lifeSpan = 2.5
        c.mainEmitter.lifeSpanVariation = 0.5
        c.mainEmitter.size = r * 0.4
        c.mainEmitter.sizeMultiplierAtEndOfLifespan = 3
        c.mainEmitter.acceleration = [0, r * 0.6, 0]
        c.mainEmitter.color = .evolving(start: .single(UIColor(white: 0.12, alpha: 0.8)), end: .single(UIColor(white: 0.55, alpha: 0.4)))
        c.mainEmitter.opacityCurve = .gradualFadeInOut
        c.mainEmitter.blendMode = .alpha
        c.mainEmitter.isLightingEnabled = false
        return c
    }

    // A marker's entity: the one it has, or a new one, tappable to follow its player.
    private func markerEntity(_ key: UInt32, mesh: MeshResource, material: UnlitMaterial) -> ModelEntity {
        if let existing = markers[key] { return existing }
        let entity = ModelEntity(mesh: mesh, materials: [material])
        // Tap to follow: 2 cm across on the table at 1×, big enough to pick by looking.
        entity.components.set(CollisionComponent(shapes: [.generateSphere(radius: 0.02 / fitScale)]))
        entity.components.set(InputTargetComponent(allowedInputTypes: .indirect))
        world.addChild(entity)
        markers[key] = entity
        return entity
    }

    // A player's spectator camera (0.22.9): while they are dead or waiting to spawn the game puts them in a free
    // camera, which 0.22.8 drew as a box in their colour, and left behind as a grey box in the air once they spawned.
    // Now it is RefractorForge's camera (src/replay_spectator.hpp) in the team's colour, turned the way they look,
    // with its see-through view cone; it goes when they spawn. Tap it to follow them as for any player.
    private var spectators: [UInt32: Int] = [:] // marker key -> the team colour its camera is dressed in
    func isSpectator(_ key: UInt32) -> Bool { spectators[key] != nil }
    private lazy var spectatorMeshes: [MeshResource?] = (0..<3).map { ReplayTable.spectatorMesh(part: $0) }
    private lazy var spectatorBodies: [SimpleMaterial] = ReplayTable.teamColours.map {
        SimpleMaterial(color: $0, roughness: 0.45, isMetallic: false)
    }
    private lazy var spectatorCones: [UnlitMaterial] = ReplayTable.teamColours.map {
        var material = UnlitMaterial(color: $0)
        material.blending = .transparent(opacity: 0.16) // RefractorForge's cone
        return material
    }
    private lazy var spectatorEdges: [UnlitMaterial] = ReplayTable.teamColours.map {
        var material = UnlitMaterial(color: $0)
        material.blending = .transparent(opacity: 0.85) // and its outline
        return material
    }
    private func showSpectator(_ m: OBRMarker, seen: inout Set<UInt32>, tops: inout [UInt32: SIMD3<Float>]) {
        guard let body = spectatorMeshes[0] else { return }
        let key = m.object
        seen.insert(key)
        let colour = Int(min(max(m.team, 0), 2))
        let entity = markerEntity(key, mesh: body, material: materials[colour])
        if entity.components.has(ModelComponent.self) { entity.components.remove(ModelComponent.self) }
        if markerModel[key] != -2 { // no vehicle or soldier model on a camera
            for child in Array(entity.children) where child.name == "model" { child.removeFromParent() }
            dressedModels[key] = nil
            markerModel[key] = -2 // anything else this id becomes is dressed again
        }
        markerPid[key] = m.pid
        var camera = entity.children.first(where: { $0.name == "spectator" })
        if camera == nil || spectators[key] != colour {
            camera?.removeFromParent()
            let made = Entity()
            made.name = "spectator"
            made.addChild(ModelEntity(mesh: body, materials: [spectatorBodies[colour]]))
            if let cone = spectatorMeshes[1] { made.addChild(ModelEntity(mesh: cone, materials: [spectatorCones[colour]])) }
            if let edges = spectatorMeshes[2] { made.addChild(ModelEntity(mesh: edges, materials: [spectatorEdges[colour]])) }
            entity.addChild(made)
            camera = made
            spectators[key] = colour
        }
        let size = openbf42ReplaySpectatorScale(fitScale * zoom) // a steady size on the table, as RefractorForge keeps it on screen
        if let camera, camera.scale.x != size { camera.scale = SIMD3(repeating: size) }
        entity.position = place(m.x, m.y, m.z)
        entity.orientation = simd_quatf(ix: -m.qx, iy: -m.qy, iz: m.qz, r: m.qw)
        tops[key] = entity.position + [0, size * 0.5 + 1.5, 0]
        if let puff = smoke.removeValue(forKey: key) { puff.removeFromParent(); smokeAt[key] = nil }
    }
    static func spectatorMesh(part: Int32) -> MeshResource? {
        var positions: UnsafePointer<Float>?, normals: UnsafePointer<Float>?, indices: UnsafePointer<UInt32>?
        var indexCount: Int32 = 0
        let n = Int(openbf42ReplaySpectatorMesh(part, &positions, &normals, &indices, &indexCount))
        guard n > 0, let positions, let normals, let indices, indexCount > 0 else { return nil }
        var descriptor = MeshDescriptor(name: "spectator \(part)")
        descriptor.positions = MeshBuffers.Positions((0..<n).map { SIMD3(positions[3 * $0], positions[3 * $0 + 1], positions[3 * $0 + 2]) })
        descriptor.normals = MeshBuffers.Normals((0..<n).map { SIMD3(normals[3 * $0], normals[3 * $0 + 1], normals[3 * $0 + 2]) })
        descriptor.primitives = .triangles((0..<Int(indexCount)).map { indices[$0] })
        do { return try MeshResource.generate(from: [descriptor]) } catch {
            replayLog("[replay] the spectator camera's shape \(part) was refused: \(error)")
            return nil
        }
    }

    func show(replay: OpaquePointer, at t: Double, shotsSince: Double) {
        // Players and vehicles.
        let count = Int(markerBuffer.withUnsafeMutableBufferPointer { openbf42ReplayMarkers(replay, t, $0.baseAddress, Int32($0.count)) })
        var seen = Set<UInt32>()
        var tops: [UInt32: SIMD3<Float>] = [:]
        for i in 0..<count {
            let m = markerBuffer[i]
            if m.camera != 0 { showSpectator(m, seen: &seen, tops: &tops); continue }
            // A parked object with no model of its own (a bridge, a crate) is not drawn as a block.
            if m.entered == 0 && (m.model < 0 || Int(m.model) >= prototypes.count || prototypes[Int(m.model)] == nil) { continue }
            let kind = Int(min(max(m.kind, 0), 3))
            let colour = m.occupied != 0 ? Int(min(max(m.team, 0), 2)) : 0
            let key = m.object
            seen.insert(key)
            let entity = markerEntity(key, mesh: meshes[kind], material: materials[colour])
            if spectators.removeValue(forKey: key) != nil { // this id was a spectator camera a moment ago
                for child in Array(entity.children) where child.name == "spectator" { child.removeFromParent() }
            }
            markerPid[key] = m.occupied != 0 ? m.pid : nil
            // The model when there is one (true scale, origin at the object), with nothing under it: the team's
            // colour is a dot in the player's name tag (0.22.8); otherwise the dot or block in the team's colour.
            let model = showModels && m.model >= 0 && Int(m.model) < prototypes.count ? Int(m.model) : -1
            let prototype = model >= 0 ? prototypes[model] : nil
            if markerModel[key] != (prototype != nil ? model : -1) {
                for child in Array(entity.children) where child.name == "model" { child.removeFromParent() }
                dressedModels[key] = nil
                if let prototype {
                    let dressed = prototype.clone(recursive: true)
                    dressed.name = "model"
                    entity.addChild(dressed)
                    dressedModels[key] = dressed
                }
                markerModel[key] = prototype != nil ? model : -1
            }
            if model >= 0, let animator, let dressed = dressedModels[key] { animator.pose(dressed, model: model, object: m.object, t: t) }
            if prototype != nil {
                if entity.components.has(ModelComponent.self) { entity.components.remove(ModelComponent.self) }
            } else if entity.model == nil {
                entity.model = ModelComponent(mesh: meshes[kind], materials: [materials[colour]])
            } else {
                if entity.model?.mesh !== meshes[kind] { entity.model?.mesh = meshes[kind] }
                entity.model?.materials = [materials[colour]]
            }
            let lift: Float = prototype != nil ? 0 : (kind == 0 ? 4 : 2) // 0.22.9: models stand on their recorded origin (the 0.1 m was for the ring)
            entity.position = place(m.x, m.y, m.z) + [0, lift, 0]
            tops[key] = entity.position + [0, prototype != nil ? prototypeHeights[model] + 1.5 : (kind == 0 ? 6 : 8), 0]
            entity.orientation = simd_quatf(ix: -m.qx, iy: -m.qy, iz: m.qz, r: m.qw)
            // A badly damaged vehicle trails smoke.
            if effectsPlayer == nil && effectsEnabled && kind != 0 && m.health >= 0 && m.health < 0.34 { // the game's armor effects do it now
                let puff: Entity
                if let existing = smoke[key] { puff = existing } else {
                    puff = Entity()
                    puff.components.set(ReplayTable.smokeTrail(metres: fitScale * zoom))
                    root.addChild(puff)
                    smoke[key] = puff
                }
                smokeAt[key] = entity.position + [0, 5, 0]
                puff.position = world.convert(position: entity.position + [0, 5, 0], to: root)
            } else if let puff = smoke.removeValue(forKey: key) {
                puff.removeFromParent()
                smokeAt[key] = nil
            }
        }
        for (key, entity) in markers where !seen.contains(key) {
            entity.removeFromParent()
            markers[key] = nil
            spectators[key] = nil
            markerPid[key] = nil
            markerModel[key] = nil // a new entity with this id (out of a vehicle, after a seek) is dressed again
            dressedModels[key] = nil
            smoke.removeValue(forKey: key)?.removeFromParent()
            smokeAt[key] = nil
        }
        let riderCount = Int(riderBuffer.withUnsafeMutableBufferPointer { openbf42ReplayRiders(replay, t, $0.baseAddress, Int32($0.count)) })
        playerAnchors = [:]
        riderObject = [:]
        for i in 0..<riderCount {
            let r = riderBuffer[i]
            riderObject[r.pid] = r.object
            if let top = tops[r.object] {
                playerAnchors[r.pid] = (top, Int(r.order))
                if r.pid == followPid { focusTarget = SIMD2(top.x, top.z) }
            }
        }

        if ctfActive { showCtf(replay: replay, at: t) }

        // Flags: the game's own (0.22.9, vision_replay_flags.swift), else a pole with a cloth in the owner's colour; the
        // control point's name above.
        let flagCount = Int(flagBuffer.withUnsafeMutableBufferPointer { openbf42ReplayFlags(replay, t, $0.baseAddress, Int32($0.count)) })
        if let flagModels { flagModels.show(flagBuffer, count: flagCount, in: world) { self.place($0, $1, $2) } }
        while flagModels == nil && flags.count < flagCount {
            // True scale (0.22.6): a 10 m pole with a 4.5 x 3 m cloth.
            let pole = ModelEntity(mesh: .generateCylinder(height: 10, radius: 0.15), materials: [poleMaterial])
            let cloth = ModelEntity(mesh: .generateBox(width: 4.5, height: 3, depth: 0.1), materials: [neutralFlag])
            cloth.name = "cloth"; cloth.position = [2.25, 3.5, 0]
            pole.addChild(cloth)
            world.addChild(pole)
            flags.append(pole)
        }
        labelAnchors = [:]
        flagTeams = (0..<flagCount).map { flagBuffer[$0].team }
        for (i, pole) in flags.enumerated() {
            pole.isEnabled = i < flagCount
            guard i < flagCount else { continue }
            let f = flagBuffer[i]
            pole.position = place(f.x, f.y, f.z) + [0, 5, 0]
            let material: UnlitMaterial = f.team == 1 || f.team == 2 ? materials[Int(f.team)] : neutralFlag
            (pole.children.first as? ModelEntity)?.model?.materials = [material]
        }
        for f in flagBuffer.prefix(flagCount) { labelAnchors[f.id] = place(f.x, f.y, f.z) + [0, 14, 0] }
        placeLabels()

        // Shots of the last moments, as short tracers along the muzzle's direction.
        // The game's projectiles and tracers fly instead when its effects could be read (0.22.7).
        let shotCount = effectsPlayer != nil ? 0 : Int(shotBuffer.withUnsafeMutableBufferPointer { openbf42ReplayShots(replay, shotsSince, t + 0.0001, $0.baseAddress, Int32($0.count)) })
        while shots.count < shotCount {
            let tracer = ModelEntity(mesh: .generateBox(width: 1.6, height: 1.6, depth: 70), materials: [shotMaterial])
            world.addChild(tracer)
            shots.append(tracer)
        }
        for (i, tracer) in shots.enumerated() {
            tracer.isEnabled = i < shotCount
            guard i < shotCount else { continue }
            let s = shotBuffer[i]
            var direction = SIMD3<Float>(s.dx, s.dy, -s.dz)
            if simd_length(direction) < 0.001 { direction = [0, 0, -1] }
            direction = simd_normalize(direction)
            tracer.orientation = simd_quatf(from: [0, 0, 1], to: direction)
            tracer.position = place(s.x, s.y, s.z) + direction * 35
        }
    }
}

// MARK: - Views

struct ReplayRoot: View {
    @ObservedObject private var model = ReplayModel.shared
    @Environment(\.dismissWindow) private var dismissWindow

    var body: some View {
        Group {
            switch model.phase {
            case .picking:
                ReplayPicker(model: model)
            case .loading(let message):
                VStack(spacing: 16) { ProgressView(); Text(message).font(.title3) }
                    .padding(40)
            case .failed(let message):
                VStack(spacing: 16) {
                    Text("This recording can't be shown").font(.title2)
                    Text(message).multilineTextAlignment(.center)
                    Button("Back to the recordings") { model.backToList() }
                }
                .padding(40).frame(maxWidth: 600)
            case .playing:
                // The map is in the room (the immersive space); this window is its control panel.
                ReplayControls(model: model)
            }
        }
        .onAppear {
            model.dismiss = { dismissWindow() }
            let roles = UIApplication.shared.openSessions.map { $0.role.rawValue }.joined(separator: ", ")
            replayLog("[replay] window open; scene roles: \(roles)")
        }
        .onDisappear { model.unload(); model.phase = .picking; model.dismiss = nil }
    }
}

// The map itself, in a mixed immersive space: a flat window (what the UIKit app gets when it asks for a
// volume, 0.22.0) clipped the map away.
struct ReplaySpaceView: View {
    @ObservedObject private var model = ReplayModel.shared
    @State private var dragFrom: SIMD3<Float>?
    @State private var turnFrom: Float?
    @State private var zoomFrom: Float?

    var body: some View {
        RealityView { content, attachments in
            content.add(model.table.stage)
            ReplaySpaceView.updates = content.subscribe(to: SceneEvents.Update.self) { event in
                let dt = event.deltaTime
                MainActor.assumeIsolated { ReplayModel.shared.tick(dt) }
            }
            replayLog("[replay] the map is in the room")
        } update: { content, attachments in
            for flag in model.flagNames {
                if let label = attachments.entity(for: "flag-\(flag.id)") { model.table.attachLabel(flag.id, label) }
            }
            for player in model.playerNames {
                if let label = attachments.entity(for: "player-\(player.id)") { model.table.attachPlayerLabel(player.id, label) }
            }
        } attachments: {
            ForEach(model.flagNames) { flag in
                Attachment(id: "flag-\(flag.id)") {
                    Text(flag.name).font(.caption).padding(.horizontal, 10).padding(.vertical, 4).glassBackgroundEffect()
                }
            }
            ForEach(model.playerNames) { player in
                Attachment(id: "player-\(player.id)") {
                    PlayerTag(pid: player.id, name: player.name, tag: model.tags.state(player.id))
                }
            }
        }
        // One hand: pinch and drag to move the map around the room.
        .gesture(DragGesture(minimumDistance: 8).targetedToAnyEntity()
            .onChanged { value in
                if turnFrom != nil || zoomFrom != nil { return } // two hands are turning or sizing it
                if model.following != nil { model.following = nil } // moving the map lets the player go
                let stage = model.table.stage
                let now = value.convert(value.location3D, from: .local, to: stage)
                if dragFrom == nil {
                    dragFrom = value.convert(value.startLocation3D, from: .local, to: stage)
                    model.table.beginMove()
                }
                if let from = dragFrom { model.table.move(by: now - from) }
            }
            .onEnded { _ in dragFrom = nil })
        // Two hands: twist to turn it like a turntable (it stays level)...
        .simultaneousGesture(RotateGesture3D(constrainedToAxis: .y).targetedToAnyEntity()
            .onChanged { value in
                if turnFrom == nil { turnFrom = model.table.yaw }
                let q = value.rotation.quaternion
                model.table.yaw = (turnFrom ?? 0) + Float(2 * atan2(q.imag.y, q.real))
                model.table.applyView()
            }
            .onEnded { _ in turnFrom = nil })
        // ...and pinch apart or together to make it bigger or smaller.
        .simultaneousGesture(MagnifyGesture().targetedToAnyEntity()
            .onChanged { value in
                if zoomFrom == nil { zoomFrom = model.table.zoom }
                model.table.zoom = min(max((zoomFrom ?? 1) * Float(value.magnification), 0.3), model.table.lifeSize)
                model.table.applyView()
            }
            .onEnded { _ in zoomFrom = nil })
        // A tap on a player's marker follows them; a tap on the map lets go.
        .simultaneousGesture(SpatialTapGesture().targetedToAnyEntity()
            .onEnded { value in
                if let pid = model.table.markerPlayer(value.entity) { model.following = model.following == pid ? nil : pid }
                else if value.entity === model.table.gestureTarget { model.following = nil } // a tap on the map itself
            })
        .onDisappear {
            ReplaySpaceView.updates?.cancel(); ReplaySpaceView.updates = nil
            replayLog("[replay] the map left the room")
            if model.phase == .playing { model.backToList() } // closed with the Digital Crown
        }
    }

    @MainActor static var updates: EventSubscription?
}

// What the name tags show besides the name (0.22.5): score · kills/deaths, and a radio call's words.
// One small state per tag, so a change redraws only the tags it touches (not all 64 at once).
@MainActor
final class TagState: ObservableObject {
    @Published var stats: String?
    @Published var radio: String?
    @Published var followed = false
    @Published var carrying: Int32 = 0 // the team whose CTF flag they carry (0.22.7)
    @Published var team: Int32 = 0     // 1 Axis, 2 Allies: the dot beside the name (0.22.8), 0 none
}
@MainActor
final class TagStore {
    private var states: [Int32: TagState] = [:]
    func state(_ pid: Int32) -> TagState {
        if let existing = states[pid] { return existing }
        let made = TagState()
        states[pid] = made
        return made
    }
    func setStats(_ all: [Int32: String]) {
        for pid in Set(all.keys).union(states.keys) { let s = state(pid); if s.stats != all[pid] { s.stats = all[pid] } }
    }
    func setRadio(_ all: [Int32: String]) {
        for pid in Set(all.keys).union(states.keys) { let s = state(pid); if s.radio != all[pid] { s.radio = all[pid] } }
    }
    func setTeams(_ all: [Int32: Int32]) {
        for pid in Set(all.keys).union(states.keys) { let s = state(pid); let team = all[pid] ?? 0; if s.team != team { s.team = team } }
    }
    func setCarrying(_ all: [Int32: Int32]) {
        for pid in Set(all.keys).union(states.keys) { let s = state(pid); let team = all[pid] ?? 0; if s.carrying != team { s.carrying = team } }
    }
    func setFollowed(_ pid: Int32?) {
        for (key, s) in states where s.followed != (key == pid) { s.followed = key == pid }
        if let pid { state(pid).followed = true }
    }
    func reset() { states = [:] }
}

// A player's name tag above their soldier or vehicle: it glows amber with the words for 3 s after a
// radio call, is outlined while followed, and a tap on it follows them.
struct PlayerTag: View {
    let pid: Int32
    let name: String
    @ObservedObject var tag: TagState

    var body: some View {
        let radio = tag.radio
        VStack(spacing: 1) {
            HStack(spacing: 5) {
                if tag.team == 1 || tag.team == 2 { TeamDot(team: tag.team) }
                if tag.carrying != 0 { CarriedFlagIcon(team: tag.carrying) }
                Text(name).fontWeight(.semibold)
                if let stats = tag.stats { Text(stats).foregroundStyle(radio == nil ? HierarchicalShapeStyle.secondary : HierarchicalShapeStyle.primary).monospacedDigit() }
            }
            if let radio { Text(radio).fontWeight(.bold) }
        }
        .font(.system(size: 11))
        .padding(.horizontal, 7).padding(.vertical, 3)
        .background(radio != nil ? Color.orange.opacity(0.85) : Color.clear, in: Capsule())
        .background { if tag.carrying != 0 && radio == nil { CarrierPulse() } }
        .overlay(Capsule().stroke(Color.yellow, lineWidth: tag.followed ? 2 : 0))
        .glassBackgroundEffect(in: Capsule())
        .onTapGesture {
            let model = ReplayModel.shared
            model.following = model.following == pid ? nil : pid
        }
    }
}

// The player's team beside their name (0.22.8): the colour the ring under their model had, Axis red, Allies blue.
struct TeamDot: View {
    let team: Int32
    var body: some View {
        Circle().fill(team == 1 ? Color(red: 0.85, green: 0.28, blue: 0.23) : Color(red: 0.23, green: 0.48, blue: 0.85))
            .frame(width: 8, height: 8)
            .overlay(Circle().stroke(Color.white.opacity(0.7), lineWidth: 1))
    }
}

// The flag a carrier holds, beside their name: the icon the game's HUD shows its carrier (Icon_flag_<nation>).
struct CarriedFlagIcon: View {
    let team: Int32
    var body: some View {
        if let image = ReplayModel.shared.table.carrierImages[team] {
            Image(uiImage: image).resizable().interpolation(.medium).aspectRatio(contentMode: .fit).frame(height: 14)
        } else {
            Image(systemName: "flag.fill").foregroundStyle(team == 1 ? Color.red : Color.blue)
        }
    }
}
// A carrier's tag pulses light yellow, as the game's name tags do (255, 255, 127).
struct CarrierPulse: View {
    @State private var bright = false
    var body: some View {
        Capsule().fill(Color(red: 1, green: 1, blue: 0.5).opacity(bright ? 0.75 : 0.2))
            .onAppear { withAnimation(.easeInOut(duration: 0.5).repeatForever(autoreverses: true)) { bright = true } }
    }
}

func replayLog(_ line: String) {
    FileHandle.standardError.write((line + "\n").data(using: .utf8)!)
}

struct ReplayControls: View {
    @ObservedObject private var eyes = ReplayEyes.shared // the first-person window (0.22.7)
    @ObservedObject var model: ReplayModel

    var body: some View {
        VStack(spacing: 10) {
            HStack(spacing: 8) {
                Text(model.title).font(.headline).lineLimit(1)
                if !model.modeName.isEmpty { Text("· " + model.modeName).font(.headline).foregroundStyle(.secondary) }
            }
            HStack(spacing: 16) {
                Button { model.playing.toggle(); if model.playing && model.time >= model.duration { model.seek(0) } } label: {
                    Image(systemName: model.playing ? "pause.fill" : "play.fill")
                }
                Slider(value: Binding(get: { model.displayTime }, set: { model.seek($0) }), in: 0...max(model.duration, 1))
                    .frame(width: 420)
                Text(clock(model.displayTime) + " / " + clock(model.duration)).monospacedDigit()
                Picker("Speed", selection: $model.speed) {
                    Text("1×").tag(1.0); Text("4×").tag(4.0); Text("16×").tag(16.0)
                }
                .pickerStyle(.segmented).frame(width: 180)
            }
            if model.panel == 0 {
                HStack(alignment: .top, spacing: 14) {
                    teamColumn(1)
                    teamColumn(2)
                }
            } else if model.panel == 1 {
                battleLog
            } else {
                lookPanel
            }
            HStack(spacing: 16) {
                Picker("Panel", selection: $model.panel) {
                    Text("Scoreboard").tag(0); Text("Battle log").tag(1); Text("Look").tag(2)
                }
                .pickerStyle(.segmented).frame(width: 330)
                Toggle("Names", isOn: $model.showNames).fixedSize()
                Button("Recenter") { model.following = nil; model.table.resetView() }
                Button("Recordings") { model.backToList() }
            }
            // Closer to the action: down to life size, a few metres from the followed player (0.22.7).
            HStack(spacing: 12) {
                Text("Zoom").foregroundStyle(.secondary)
                Button { model.table.zoom(by: 1 / 3) } label: { Image(systemName: "minus.magnifyingglass") }
                Button { model.table.zoom(by: 3) } label: { Image(systemName: "plus.magnifyingglass") }
                Button("10 ft away") { model.table.zoomToLifeSize() }
                    .disabled(model.following == nil)
                // A second window: what the followed player sees.
                Toggle("Camera", isOn: $eyes.enabled).fixedSize() // 0.22.9: first person, chase, orbit and fly-by
            }
            // Turns the map so that side faces you (its south edge faces you at first).
            HStack(spacing: 12) {
                Text("View from").foregroundStyle(.secondary)
                Button("South") { model.table.face(.south) }
                Button("West") { model.table.face(.west) }
                Button("North") { model.table.face(.north) }
                Button("East") { model.table.face(.east) }
            }
            Text("Replays: BattleView by Skandia · play.bfstats.io").font(.caption).foregroundStyle(.secondary)
        }
        .padding(20)
        .frame(minWidth: 880) // wide enough for every button (0.22.6 cut off Recordings)
    }

    private static let teamNames = ["", "Axis", "Allies"]
    private static let teamColours = [Color.gray, Color(red: 0.85, green: 0.28, blue: 0.23), Color(red: 0.23, green: 0.48, blue: 0.85)]

    // The mode's headline for a team: tickets and flags held in Conquest and Co-op, captures in CTF,
    // objectives (and tickets) in Objective mode.
    private func summary(_ team: Int) -> String {
        let line = model.teamLines[team]
        let ticket = team == 1 ? model.tickets.0 : model.tickets.1
        let flags = model.flagNames.count
        switch model.modeName {
        case "Capture the Flag": return "Flags captured \(line.captures)"
        case "Objective": return "Objectives \(line.objectives)" + (ticket >= 0 ? "  ·  Tickets \(ticket)" : "")
        default:
            var text = ticket >= 0 ? "Tickets \(ticket)" : "Score \(line.total)"
            if flags > 0 { text += "  ·  Flags \(line.flags) of \(flags)" }
            return text
        }
    }

    private func teamColumn(_ team: Int) -> some View {
        let rows = model.boardRows.filter { Int($0.team) == team }
        return VStack(alignment: .leading, spacing: 4) {
            HStack {
                Text(Self.teamNames[team]).font(.title3).fontWeight(.bold).foregroundStyle(Self.teamColours[team])
                Spacer()
                Text("\(model.teamLines[team].players) players").font(.caption).foregroundStyle(.secondary)
            }
            Text(summary(team)).font(.subheadline).monospacedDigit()
            Divider()
            HStack {
                Text("Player").frame(maxWidth: .infinity, alignment: .leading)
                Text("Score").frame(width: 50, alignment: .trailing)
                Text("K").frame(width: 30, alignment: .trailing)
                Text("D").frame(width: 30, alignment: .trailing)
            }
            .font(.caption).foregroundStyle(.secondary)
            // Every player of the team, best first; the list scrolls when it is longer than the panel (0.22.6).
            ScrollView {
                LazyVStack(spacing: 4) {
                    ForEach(rows) { row in
                        HStack {
                            Text(row.name).lineLimit(1).frame(maxWidth: .infinity, alignment: .leading)
                                .fontWeight(model.following == row.id ? .bold : .regular)
                            Text("\(row.score)").frame(width: 50, alignment: .trailing)
                            Text("\(row.kills)").frame(width: 30, alignment: .trailing)
                            Text("\(row.deaths)").frame(width: 30, alignment: .trailing)
                        }
                        .font(.callout).monospacedDigit()
                        .contentShape(Rectangle())
                        .onTapGesture { model.following = model.following == row.id ? nil : row.id } // follow from the board too
                    }
                }
            }
            .frame(height: min(CGFloat(max(rows.count, 1)) * 26, 330))
        }
        .padding(12)
        .frame(width: 330, alignment: .topLeading)
        .background(Self.teamColours[team].opacity(0.12), in: RoundedRectangle(cornerRadius: 14))
    }

    // The Look settings: keep the original look or use the app's upgraded visuals.
    private var lookPanel: some View {
        VStack(alignment: .leading, spacing: 14) {
            lookRow("Textures", $model.hdTextures, "Original", "HD")
            lookRow("Water", $model.enhancedWater, "Original", "Enhanced")
            lookRow("Players and vehicles", $model.showModels, "Dots", "Models")
            lookRow("Lightmaps", $model.lightmaps, "Off", "On")
            lookRow("Fog", $model.fog, "Off", "On")
            lookRow("Effects", $model.effects, "Off", "On")
            Text("HD textures come from the HD Remaster archives added in OpenBF42; changing textures rebuilds the map and carries on where you were.")
                .font(.caption).foregroundStyle(.secondary)
        }
        .padding(16)
        .frame(width: 674, alignment: .leading)
        .background(Color.black.opacity(0.15), in: RoundedRectangle(cornerRadius: 14))
    }

    private func lookRow(_ title: String, _ value: Binding<Bool>, _ off: String, _ on: String) -> some View {
        HStack(spacing: 16) {
            Text(title).frame(width: 110, alignment: .leading)
            Picker(title, selection: value) { Text(off).tag(false); Text(on).tag(true) }
                .pickerStyle(.segmented).frame(width: 280)
        }
    }

    // Chat, kills, captures and radio, newest at the bottom.
    private var battleLog: some View {
        ScrollViewReader { scroller in
            ScrollView {
                VStack(alignment: .leading, spacing: 3) {
                    ForEach(model.logEntries) { entry in
                        HStack(alignment: .firstTextBaseline, spacing: 8) {
                            Text(clock(entry.t)).font(.caption).foregroundStyle(.secondary).monospacedDigit().frame(width: 44, alignment: .trailing)
                            Text(entry.text).font(.callout).foregroundStyle(colour(entry)).italic(entry.kind == 1)
                                .frame(maxWidth: .infinity, alignment: .leading)
                        }
                        .id(entry.id)
                    }
                }
                .padding(10)
            }
            .frame(width: 674, height: 300)
            .background(Color.black.opacity(0.15), in: RoundedRectangle(cornerRadius: 14))
            .onChange(of: model.logEntries) { scroller.scrollTo(model.logEntries.last?.id, anchor: .bottom) }
            .onAppear { scroller.scrollTo(model.logEntries.last?.id, anchor: .bottom) }
        }
    }

    private func colour(_ entry: ReplayModel.LogEntry) -> Color {
        switch entry.kind {
        case 1: return .secondary                                  // the server
        case 2, 3: return Color(white: 0.8)                        // kills, team kills
        case 4, 5: return Color(red: 0.5, green: 0.9, blue: 0.5)   // captures, objectives
        case 6: return Color(red: 1, green: 0.75, blue: 0.3)       // radio
        default: return entry.team == 1 || entry.team == 2 ? Self.teamColours[Int(entry.team)].opacity(0.95) : .primary
        }
    }

    private func clock(_ seconds: Double) -> String {
        let s = Int(max(seconds, 0))
        return String(format: "%d:%02d", s / 60, s % 60)
    }
}

struct ReplayPicker: View {
    @ObservedObject var model: ReplayModel

    var body: some View {
        NavigationStack {
            Group {
                if let message = model.listMessage {
                    VStack(spacing: 16) {
                        if message.hasPrefix("Loading") { ProgressView() }
                        Text(message).multilineTextAlignment(.center)
                    }
                } else {
                    List(model.listings) { item in
                        let installed = model.available[ReplayModel.key(item.mod, item.level)] ?? false
                        // A row whose map seems missing still opens: the bridge then says what is missing.
                        Button { model.open(item) } label: { row(item, installed: installed) }
                            .disabled((item.game ?? "bf1942").lowercased() != "bf1942")
                    }
                }
            }
            .navigationTitle("Replays")
            .toolbar {
                ToolbarItem(placement: .bottomOrnament) {
                    Text("Recordings from BattleView by Skandia (play.bfstats.io)").font(.caption)
                }
            }
        }
        .frame(width: 860, height: 580)
        .task { await model.loadList() }
    }

    private func row(_ item: ReplayListing, installed: Bool) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(item.title ?? item.slug).font(.headline).lineLimit(1)
            HStack(spacing: 12) {
                Text((item.level ?? "?").replacingOccurrences(of: "_", with: " ").capitalized)
                Text(item.mod ?? "bf1942")
                if let seconds = item.durationSeconds { Text("\(Int(seconds) / 60) min") }
                if let players = item.playerCount { Text("\(players) players") }
                // Who recorded it: one player's view, or the server's view of the whole battlefield.
                if item.source == "server" { Text("Server recording").foregroundStyle(.green) }
                else if item.source == "client" { Text("Player recording").foregroundStyle(.teal) }
                if !installed { Text("map not on this device").foregroundStyle(.orange) }
            }
            .font(.subheadline).foregroundStyle(.secondary)
        }
    }
}

// MARK: - Opening and closing from the UIKit app

final class OpenBF42ReplayScene: UIResponder, UIHostingSceneDelegate {
    static var rootScene: some SwiftUI.Scene { // RealityKit has a Scene too
        WindowGroup(id: "replays") {
            ReplayRoot()
        }
        .windowResizability(.contentSize)
    }
}

final class OpenBF42ReplaySpaceScene: UIResponder, UIHostingSceneDelegate {
    static var rootScene: some SwiftUI.Scene {
        ImmersiveSpace(id: "replay-table") {
            ReplaySpaceView()
        }
        .immersionStyle(selection: Binding<any ImmersionStyle>.constant(MixedImmersionStyle.mixed), in: .mixed)
    }
}

@MainActor
enum ReplaySpace {
    static func open() {
        guard let request = UISceneSessionActivationRequest(hostingDelegateClass: OpenBF42ReplaySpaceScene.self, id: "replay-table") else {
            replayLog("[replay] the map's space could not be requested")
            return
        }
        replayLog("[replay] opening the map's space")
        UIApplication.shared.activateSceneSession(for: request) { error in
            replayLog("[replay] the map's space did not open: \(error.localizedDescription)")
        }
    }
    // The app has one immersive space at a time (the game's surround uses the other kind of scene too).
    static func close() {
        for session in UIApplication.shared.openSessions where session.role == .immersiveSpaceApplication {
            UIApplication.shared.requestSceneSessionDestruction(session, options: nil, errorHandler: nil)
        }
    }
}

@_cdecl("openbf42OpenReplays")
public func openbf42OpenReplays() {
    MainActor.assumeIsolated {
        guard let request = UISceneSessionActivationRequest(hostingDelegateClass: OpenBF42ReplayScene.self, id: "replays") else {
            replayLog("[replay] the window could not be requested")
            return
        }
        UIApplication.shared.activateSceneSession(for: request) { error in
            replayLog("[replay] the window did not open: \(error.localizedDescription)")
        }
    }
}

// Called when the game starts: the replay window and its map close first, so the two never run together.
@_cdecl("openbf42CloseReplays")
public func openbf42CloseReplays() {
    MainActor.assumeIsolated {
        ReplayModel.shared.unload()
        ReplayModel.shared.dismiss?()
    }
}
