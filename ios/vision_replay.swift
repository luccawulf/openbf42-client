// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.0): a BattleView recording as a model battlefield in the room. Since 0.22.2 the map
// is in a mixed immersive space and the window holds the list and the controls.
// Recordings: BattleView by Skandia (play.bfstats.io, sila-skandia/bfstats, MIT), used with his OK.
// The map is built on the device from the game files imported into OpenBF42 (replay_bridge.mm);
// nothing taken from the game ships with the app.
import Foundation
import Metal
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
    var dismiss: (() -> Void)?

    var time: Double = 0
    private var replay: OpaquePointer?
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

    func open(_ listing: ReplayListing) {
        guard let path = listing.recordingUrl, let url = URL(string: path, relativeTo: replaySite) else { return }
        unload()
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
                let loaded = await Task.detached(priority: .userInitiated) { () -> (OpaquePointer?, OpaquePointer?, String) in
                    var error = [CChar](repeating: 0, count: 512)
                    guard let replay = openbf42ReplayOpen(file.path, &error, Int32(error.count)) else {
                        return (nil, nil, String(cString: error))
                    }
                    let mod = String(cString: openbf42ReplayMod(replay)), level = String(cString: openbf42ReplayLevel(replay))
                    guard let map = openbf42ReplayLoadMap(mod, level, 256, &error, Int32(error.count)) else {
                        openbf42ReplayFree(replay)
                        return (nil, nil, String(cString: error))
                    }
                    return (replay, map, "")
                }.value
                guard let replay = loaded.0, let map = loaded.1 else {
                    if loaded.2.hasPrefix("The recording") { try? FileManager.default.removeItem(at: file) } // a bad download is fetched again
                    phase = .failed(loaded.2); return
                }
                do { try await table.build(map: map) } catch {
                    openbf42ReplayFreeMap(map); openbf42ReplayFree(replay)
                    throw error
                }
                openbf42ReplayFreeMap(map)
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
                time = 0; lastShown = -1; displayTime = 0; playing = true
                phase = .playing
                ReplaySpace.open()
            } catch {
                phase = .failed(error.localizedDescription)
            }
        }
    }

    func unload() {
        ReplaySpace.close()
        playing = false
        table.clear()
        if let replay { openbf42ReplayFree(replay) }
        replay = nil
        duration = 0; time = 0; displayTime = 0; tickets = (-1, -1); flagNames = []; playerNames = []
    }

    func backToList() { unload(); phase = .picking }

    func seek(_ t: Double) { time = min(max(t, 0), duration); displayTime = time; lastShown = -1 }

    // Every frame, from RealityKit.
    func tick(_ dt: Double) {
        table.ease(dt)
        guard let replay, phase == .playing else { return }
        if playing {
            time = min(time + dt * speed, duration)
            if time >= duration { playing = false }
        }
        if time == lastShown && !playing { return }
        lastShown = time
        table.show(replay: replay, at: time, shotsSince: playing ? time - 0.3 : time)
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
    private let world = Entity() // the map in BF metres; scaled to fit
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
    var showNames = true { didSet { placeLabels() } }
    private var markers: [UInt32: ModelEntity] = [:]
    private var flags: [ModelEntity] = []
    private var shots: [ModelEntity] = []
    private var markerBuffer = [OBRMarker](repeating: OBRMarker(), count: 1024)
    private var flagBuffer = [OBRFlag](repeating: OBRFlag(), count: 64)
    private var shotBuffer = [OBRShot](repeating: OBRShot(), count: 128)
    private lazy var meshes: [MeshResource] = [
        .generateSphere(radius: 9),                                             // soldier
        .generateBox(width: 22, height: 12, depth: 30, cornerRadius: 3),       // ground vehicle
        .generateBox(width: 44, height: 6, depth: 36, cornerRadius: 3),        // aircraft
        .generateBox(width: 26, height: 14, depth: 90, cornerRadius: 6),       // ship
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
    static func texture(_ pixels: UnsafePointer<UInt8>, width: Int, height: Int, alpha: Bool) async throws -> TextureResource {
        let data = Data(bytes: pixels, count: width * height * 4)
        let info = alpha ? CGImageAlphaInfo.last : CGImageAlphaInfo.noneSkipLast
        guard let provider = CGDataProvider(data: data as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                                  space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: info.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else {
            throw NSError(domain: "Replay", code: 2, userInfo: [NSLocalizedDescriptionKey: "A texture could not be made"])
        }
        return try await TextureResource(image: image, options: .init(semantic: .color))
    }

    private static func repeating(_ texture: TextureResource) -> MaterialParameters.Texture {
        let sampler = MTLSamplerDescriptor()
        sampler.sAddressMode = .repeat; sampler.tAddressMode = .repeat
        sampler.minFilter = .linear; sampler.magFilter = .linear; sampler.mipFilter = .linear
        return MaterialParameters.Texture(texture, sampler: .init(sampler))
    }

    func build(map: OpaquePointer) async throws {
        var info = OBRMapInfo()
        openbf42ReplayMapInfo(map, &info)
        let side = Int(info.side), atlasSide = Int(info.atlasSide)
        guard side >= 2, atlasSide > 0, let heights = openbf42ReplayMapHeights(map), let atlas = openbf42ReplayMapAtlas(map) else {
            throw NSError(domain: "Replay", code: 1, userInfo: [NSLocalizedDescriptionKey: "The map is empty"])
        }
        worldSize = info.worldSize
        baseHeight = info.minHeight
        fitScale = 0.9 / worldSize

        // Terrain: BF x → x, BF z → −z (RealityKit is right-handed), heights above the lowest point.
        let step = worldSize / Float(side - 1), half = worldSize / 2
        var positions = [SIMD3<Float>](), normals = [SIMD3<Float>](), uvs = [SIMD2<Float>]()
        positions.reserveCapacity(side * side); normals.reserveCapacity(side * side); uvs.reserveCapacity(side * side)
        func h(_ x: Int, _ z: Int) -> Float { heights[min(max(z, 0), side - 1) * side + min(max(x, 0), side - 1)] - baseHeight }
        for z in 0..<side {
            for x in 0..<side {
                let bx = Float(x) * step, bz = Float(z) * step
                positions.append([bx - half, h(x, z), -(bz - half)])
                let dx = (h(x + 1, z) - h(x - 1, z)) / (2 * step), dz = (h(x, z + 1) - h(x, z - 1)) / (2 * step)
                normals.append(simd_normalize(SIMD3<Float>(-dx, 1, dz)))
                // The colour map's row 0 is z 0; RealityKit's v runs from the bottom of the image.
                uvs.append([bx / worldSize, 1 - bz / worldSize])
            }
        }
        var indices = [UInt32]()
        indices.reserveCapacity((side - 1) * (side - 1) * 6)
        for z in 0..<(side - 1) {
            for x in 0..<(side - 1) {
                let a = UInt32(z * side + x), b = a + 1, c = a + UInt32(side), d = c + 1
                indices += [a, b, c, b, d, c]
            }
        }
        var descriptor = MeshDescriptor(name: "terrain")
        descriptor.positions = MeshBuffers.Positions(positions)
        descriptor.normals = MeshBuffers.Normals(normals)
        descriptor.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
        descriptor.primitives = .triangles(indices)
        let mesh = try MeshResource.generate(from: [descriptor])

        let texture = try await ReplayTable.texture(atlas, width: atlasSide, height: atlasSide, alpha: false)
        var ground = UnlitMaterial()
        ground.color = .init(tint: .white, texture: .init(texture))
        let terrain = ModelEntity(mesh: mesh, materials: [ground])
        terrain.name = "terrain"
        world.addChild(terrain)

        if info.waterLevel > info.minHeight { try await addWater(map: map, level: info.waterLevel - baseHeight) }
        try await addStatics(map: map)

        // Something to point at: the whole map is the gestures' target.
        let height = max(info.maxHeight - info.minHeight, 10)
        world.components.set(CollisionComponent(shapes: [ShapeResource.generateBox(width: worldSize, height: height + 40, depth: worldSize)
            .offsetBy(translation: [0, height / 2, 0])]))
        world.components.set(InputTargetComponent())
        resetView()
    }

    // The level's water: its own texture, repeated every `tile` metres, tinted towards its deep colour.
    private func addWater(map: OpaquePointer, level: Float) async throws {
        var tile: Float = 32, red: Float = 0.16, green: Float = 0.36, blue: Float = 0.52
        openbf42ReplayMapWaterLook(map, &tile, &red, &green, &blue)
        if !(tile > 0) { tile = 32 }
        let tint = UIColor(red: CGFloat(0.5 + red / 2), green: CGFloat(0.5 + green / 2), blue: CGFloat(0.5 + blue / 2), alpha: 1)
        var water = UnlitMaterial(color: UIColor(red: CGFloat(red), green: CGFloat(green), blue: CGFloat(blue), alpha: 1))
        var width: UInt32 = 0, height: UInt32 = 0
        if let pixels = openbf42ReplayMapWaterTexture(map, &width, &height), width > 0, height > 0,
           let texture = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: false) {
            water.color = .init(tint: tint, texture: ReplayTable.repeating(texture))
        }
        water.blending = .transparent(opacity: 0.7)
        let h = worldSize / 2, r = worldSize * tile / 16 // the game repeats the texture tile times every 16 m
        var sheet = MeshDescriptor(name: "water")
        sheet.positions = MeshBuffers.Positions([[-h, 0, -h], [-h, 0, h], [h, 0, h], [h, 0, -h]])
        sheet.normals = MeshBuffers.Normals([[0, 1, 0], [0, 1, 0], [0, 1, 0], [0, 1, 0]])
        sheet.textureCoordinates = MeshBuffers.TextureCoordinates([[0, 0], [0, r], [r, r], [r, 0]])
        sheet.primitives = .triangles([0, 1, 2, 0, 2, 3])
        let entity = ModelEntity(mesh: try MeshResource.generate(from: [sheet]), materials: [water])
        entity.position = [0, level, 0]
        world.addChild(entity)
    }

    // Buildings, bridges, walls and trees: one entity per batch the bridge made (already in table metres).
    private func addStatics(map: OpaquePointer) async throws {
        let textureCount = Int(openbf42ReplayMapTextureCount(map))
        var textures = [TextureResource?](repeating: nil, count: textureCount)
        var masks = [TextureResource?](repeating: nil, count: textureCount) // cut-outs: RealityKit reads an opacity texture
        for i in 0..<textureCount {
            var width: UInt32 = 0, height: UInt32 = 0
            if let pixels = openbf42ReplayMapTexture(map, Int32(i), &width, &height), width > 0, height > 0 {
                textures[i] = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: false)
            }
            if let mask = openbf42ReplayMapTextureMask(map, Int32(i), &width, &height), width > 0, height > 0 {
                masks[i] = try? await ReplayTable.texture(mask, width: Int(width), height: Int(height), alpha: false)
            }
        }
        let statics = Entity()
        statics.name = "statics"
        var triangles = 0
        for b in 0..<Int(openbf42ReplayMapBatchCount(map)) {
            var info = OBRBatchInfo()
            openbf42ReplayMapBatchInfo(map, Int32(b), &info)
            let n = Int(info.vertexCount), count = Int(info.indexCount)
            guard n > 0, count >= 3, let p = openbf42ReplayMapBatchPositions(map, Int32(b)), let nm = openbf42ReplayMapBatchNormals(map, Int32(b)),
                  let uv = openbf42ReplayMapBatchUVs(map, Int32(b)), let idx = openbf42ReplayMapBatchIndices(map, Int32(b)) else { continue }
            var positions = [SIMD3<Float>](), normals = [SIMD3<Float>](), uvs = [SIMD2<Float>]()
            positions.reserveCapacity(n); normals.reserveCapacity(n); uvs.reserveCapacity(n)
            for v in 0..<n {
                positions.append([p[3 * v], p[3 * v + 1], p[3 * v + 2]])
                normals.append([nm[3 * v], nm[3 * v + 1], nm[3 * v + 2]])
                uvs.append([uv[2 * v], 1 - uv[2 * v + 1]]) // the game's v runs down the image, RealityKit's up
            }
            var descriptor = MeshDescriptor(name: "statics\(b)")
            descriptor.positions = MeshBuffers.Positions(positions)
            descriptor.normals = MeshBuffers.Normals(normals)
            descriptor.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
            descriptor.primitives = .triangles(Array(UnsafeBufferPointer(start: idx, count: count)))
            var material = PhysicallyBasedMaterial()
            let texture = info.texture >= 0 && Int(info.texture) < textures.count ? textures[Int(info.texture)] : nil
            if let texture {
                material.baseColor = .init(tint: .white, texture: ReplayTable.repeating(texture))
                let mask = info.texture >= 0 && Int(info.texture) < masks.count ? masks[Int(info.texture)] : nil
                if let mask, info.alphaTest != 0 || info.transparent != 0 {
                    material.blending = .transparent(opacity: .init(texture: ReplayTable.repeating(mask)))
                    if info.alphaTest != 0 { material.opacityThreshold = info.alphaRef } // a hard cut: trees, fences
                }
            } else {
                material.baseColor = .init(tint: UIColor(white: 0.6, alpha: 1))
            }
            material.roughness = 1.0
            material.metallic = 0.0
            if info.twoSided != 0 { material.faceCulling = .none }
            guard let mesh = try? MeshResource.generate(from: [descriptor]) else { continue }
            statics.addChild(ModelEntity(mesh: mesh, materials: [material]))
            triangles += count / 3
            await Task.yield() // keeps the "Building the map" spinner turning on big maps
        }
        world.addChild(statics)
        replayLog("[replay] buildings on the table: \(statics.children.count) parts, \(triangles) triangles, \(textureCount) textures")
    }

    func clear() {
        for child in Array(world.children) { child.removeFromParent() }
        world.components.remove(CollisionComponent.self)
        for label in labels.values { label.removeFromParent() }
        for label in playerLabels.values { label.removeFromParent() }
        markers = [:]; flags = []; shots = []; labels = [:]; labelAnchors = [:]; playerLabels = [:]; playerAnchors = [:]
    }

    var gestureTarget: Entity { world }

    // Back in front of the wearer, facing them as it first did, at its first size.
    func resetView() { root.position = ReplayTable.home; yaw = 0; zoom = 1; targetYaw = nil; applyView() }

    func applyView() {
        pivot.orientation = simd_quatf(angle: yaw, axis: [0, 1, 0]) // turntable only: the map stays level
        pivot.scale = SIMD3(repeating: zoom)
        world.scale = SIMD3(repeating: fitScale)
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
        guard let target = targetYaw else { return }
        var delta = (target - yaw).truncatingRemainder(dividingBy: 2 * .pi)
        if delta > .pi { delta -= 2 * .pi } else if delta < -.pi { delta += 2 * .pi }
        if abs(delta) < 0.002 { yaw = target; targetYaw = nil } else { yaw += delta * min(1, Float(dt) * 10) }
        applyView()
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

    private func place(_ x: Float, _ y: Float, _ z: Float) -> SIMD3<Float> { [x - worldSize / 2, y - baseHeight, -(z - worldSize / 2)] }

    func show(replay: OpaquePointer, at t: Double, shotsSince: Double) {
        // Players and vehicles.
        let count = Int(markerBuffer.withUnsafeMutableBufferPointer { openbf42ReplayMarkers(replay, t, $0.baseAddress, Int32($0.count)) })
        var seen = Set<UInt32>()
        var tops: [UInt32: SIMD3<Float>] = [:]
        for i in 0..<count {
            let m = markerBuffer[i]
            let kind = Int(min(max(m.kind, 0), 3))
            let colour = m.occupied != 0 ? Int(min(max(m.team, 0), 2)) : 0
            let key = m.object
            seen.insert(key)
            let entity: ModelEntity
            if let existing = markers[key] { entity = existing } else {
                entity = ModelEntity(mesh: meshes[kind], materials: [materials[colour]])
                world.addChild(entity)
                markers[key] = entity
            }
            if entity.model?.mesh !== meshes[kind] { entity.model?.mesh = meshes[kind] }
            entity.model?.materials = [materials[colour]]
            let lift: Float = kind == 0 ? 9 : 6
            entity.position = place(m.x, m.y, m.z) + [0, lift, 0]
            tops[key] = entity.position + [0, kind == 0 ? 12 : 16, 0]
            entity.orientation = simd_quatf(ix: -m.qx, iy: -m.qy, iz: m.qz, r: m.qw)
        }
        for (key, entity) in markers where !seen.contains(key) {
            entity.removeFromParent()
            markers[key] = nil
        }
        let riderCount = Int(riderBuffer.withUnsafeMutableBufferPointer { openbf42ReplayRiders(replay, t, $0.baseAddress, Int32($0.count)) })
        playerAnchors = [:]
        for i in 0..<riderCount {
            let r = riderBuffer[i]
            if let top = tops[r.object] { playerAnchors[r.pid] = (top, Int(r.order)) }
        }

        // Flags: a pole with a cloth in the owner's colour, and the control point's name above.
        let flagCount = Int(flagBuffer.withUnsafeMutableBufferPointer { openbf42ReplayFlags(replay, t, $0.baseAddress, Int32($0.count)) })
        while flags.count < flagCount {
            let pole = ModelEntity(mesh: .generateCylinder(height: 70, radius: 2.5), materials: [poleMaterial])
            let cloth = ModelEntity(mesh: .generateBox(width: 40, height: 26, depth: 0.6), materials: [neutralFlag])
            cloth.name = "cloth"; cloth.position = [20, 22, 0]
            pole.addChild(cloth)
            world.addChild(pole)
            flags.append(pole)
        }
        labelAnchors = [:]
        for (i, pole) in flags.enumerated() {
            pole.isEnabled = i < flagCount
            guard i < flagCount else { continue }
            let f = flagBuffer[i]
            let base = place(f.x, f.y, f.z)
            pole.position = base + [0, 35, 0]
            let material: UnlitMaterial = f.team == 1 || f.team == 2 ? materials[Int(f.team)] : neutralFlag
            (pole.children.first as? ModelEntity)?.model?.materials = [material]
            labelAnchors[f.id] = base + [0, 90, 0]
        }
        placeLabels()

        // Shots of the last moments, as short tracers along the muzzle's direction.
        let shotCount = Int(shotBuffer.withUnsafeMutableBufferPointer { openbf42ReplayShots(replay, shotsSince, t + 0.0001, $0.baseAddress, Int32($0.count)) })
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
                    Text(player.name).font(.system(size: 11)).padding(.horizontal, 6).padding(.vertical, 2).glassBackgroundEffect()
                }
            }
        }
        // One hand: pinch and drag to move the map around the room.
        .gesture(DragGesture(minimumDistance: 2).targetedToAnyEntity()
            .onChanged { value in
                if turnFrom != nil || zoomFrom != nil { return } // two hands are turning or sizing it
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
                model.table.zoom = min(max((zoomFrom ?? 1) * Float(value.magnification), 0.3), 8)
                model.table.applyView()
            }
            .onEnded { _ in zoomFrom = nil })
        .onDisappear {
            ReplaySpaceView.updates?.cancel(); ReplaySpaceView.updates = nil
            replayLog("[replay] the map left the room")
            if model.phase == .playing { model.backToList() } // closed with the Digital Crown
        }
    }

    @MainActor static var updates: EventSubscription?
}

func replayLog(_ line: String) {
    FileHandle.standardError.write((line + "\n").data(using: .utf8)!)
}

struct ReplayControls: View {
    @ObservedObject var model: ReplayModel

    var body: some View {
        VStack(spacing: 10) {
            Text(model.title).font(.headline).lineLimit(1)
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
            HStack(spacing: 16) {
                if model.tickets.0 >= 0 { Text("Axis \(model.tickets.0)  ·  Allies \(model.tickets.1)").monospacedDigit() }
                Toggle("Names", isOn: $model.showNames).fixedSize()
                Button("Recenter") { model.table.resetView() }
                Button("Recordings") { model.backToList() }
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
        .frame(width: 760, height: 560)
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
