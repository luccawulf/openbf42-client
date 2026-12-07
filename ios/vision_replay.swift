// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.0): a BattleView recording as a model battlefield in the room. Since 0.22.2 the map
// is in a mixed immersive space and the window holds the list and the controls.
// Recordings: BattleView by Skandia (play.bfstats.io, sila-skandia/bfstats, MIT), used with his OK.
// The map is built on the device from the game files imported into OpenBF42 (replay_bridge.mm);
// nothing taken from the game ships with the app.
import Foundation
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
                try await table.build(map: map)
                openbf42ReplayFreeMap(map)
                self.replay = replay
                duration = openbf42ReplayDuration(replay)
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
        duration = 0; time = 0; displayTime = 0; tickets = (-1, -1)
    }

    func backToList() { unload(); phase = .picking }

    func seek(_ t: Double) { time = min(max(t, 0), duration); displayTime = time; lastShown = -1 }

    // Every frame, from RealityKit.
    func tick(_ dt: Double) {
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
    let root = Entity()          // placed in the room
    private let pivot = Entity() // turned, tilted and zoomed by gestures
    private let world = Entity() // the map in BF metres; scaled to fit
    private var worldSize: Float = 2048
    private var baseHeight: Float = 0
    private var fitScale: Float = 1
    private var focus = SIMD2<Float>(0, 0)
    var yaw: Float = 0, tilt: Float = 0, zoom: Float = 1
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
    private lazy var shotMaterial = UnlitMaterial(color: UIColor(red: 1, green: 0.85, blue: 0.35, alpha: 1))

    init() {
        root.addChild(pivot)
        pivot.addChild(world)
        // In the immersive space (0.22.2) the origin is the floor where the wearer stood when it opened:
        // the map lies at table height, a little under a metre in front of them.
        root.position = [0, 0.85, -0.9]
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

        let data = Data(bytes: atlas, count: atlasSide * atlasSide * 4)
        guard let provider = CGDataProvider(data: data as CFData),
              let image = CGImage(width: atlasSide, height: atlasSide, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: atlasSide * 4,
                                  space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else {
            throw NSError(domain: "Replay", code: 2, userInfo: [NSLocalizedDescriptionKey: "The colour map could not be made"])
        }
        let texture = try await TextureResource(image: image, options: .init(semantic: .color))
        var ground = UnlitMaterial()
        ground.color = .init(tint: .white, texture: .init(texture))
        let terrain = ModelEntity(mesh: mesh, materials: [ground])
        terrain.name = "terrain"
        world.addChild(terrain)

        if info.waterLevel > info.minHeight {
            var water = UnlitMaterial(color: UIColor(red: 0.16, green: 0.36, blue: 0.52, alpha: 1))
            water.blending = .transparent(opacity: 0.55)
            let sheet = ModelEntity(mesh: .generatePlane(width: worldSize, depth: worldSize), materials: [water])
            sheet.position = [0, info.waterLevel - baseHeight, 0]
            world.addChild(sheet)
        }

        // Something to point at: the whole map is the gestures' target.
        let height = max(info.maxHeight - info.minHeight, 10)
        world.components.set(CollisionComponent(shapes: [ShapeResource.generateBox(width: worldSize, height: height + 40, depth: worldSize)
            .offsetBy(translation: [0, height / 2, 0])]))
        world.components.set(InputTargetComponent())
        resetView()
    }

    func clear() {
        for child in Array(world.children) { child.removeFromParent() }
        world.components.remove(CollisionComponent.self)
        markers = [:]; flags = []; shots = []
    }

    var gestureTarget: Entity { world }

    func resetView() { yaw = 0; tilt = 0; zoom = 1; focus = .zero; applyView() }

    func applyView() {
        pivot.orientation = simd_quatf(angle: tilt, axis: [1, 0, 0]) * simd_quatf(angle: yaw, axis: [0, 1, 0])
        pivot.scale = SIMD3(repeating: zoom)
        world.scale = SIMD3(repeating: fitScale)
        world.position = SIMD3(-focus.x * fitScale, 0, -focus.y * fitScale)
    }

    // Centre the view on a point of the map (in the world entity's own metres).
    func focus(on point: SIMD3<Float>) {
        focus = SIMD2(min(max(point.x, -worldSize / 2), worldSize / 2), min(max(point.z, -worldSize / 2), worldSize / 2))
        applyView()
    }

    private func place(_ x: Float, _ y: Float, _ z: Float) -> SIMD3<Float> { [x - worldSize / 2, y - baseHeight, -(z - worldSize / 2)] }

    func show(replay: OpaquePointer, at t: Double, shotsSince: Double) {
        // Players and vehicles.
        let count = Int(markerBuffer.withUnsafeMutableBufferPointer { openbf42ReplayMarkers(replay, t, $0.baseAddress, Int32($0.count)) })
        var seen = Set<UInt32>()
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
            entity.orientation = simd_quatf(ix: -m.qx, iy: -m.qy, iz: m.qz, r: m.qw)
        }
        for (key, entity) in markers where !seen.contains(key) {
            entity.removeFromParent()
            markers[key] = nil
        }

        // Flags: a pole and a disc in the owner's colour.
        let flagCount = Int(flagBuffer.withUnsafeMutableBufferPointer { openbf42ReplayFlags(replay, t, $0.baseAddress, Int32($0.count)) })
        while flags.count < flagCount {
            let pole = ModelEntity(mesh: .generateCylinder(height: 70, radius: 2.5), materials: [neutralFlag])
            let disc = ModelEntity(mesh: .generateCylinder(height: 4, radius: 22), materials: [neutralFlag])
            disc.name = "disc"; disc.position = [0, 35, 0]
            pole.addChild(disc)
            world.addChild(pole)
            flags.append(pole)
        }
        for (i, pole) in flags.enumerated() {
            pole.isEnabled = i < flagCount
            guard i < flagCount else { continue }
            let f = flagBuffer[i]
            pole.position = place(f.x, f.y, f.z) + [0, 35, 0]
            let material: UnlitMaterial = f.team == 1 || f.team == 2 ? materials[Int(f.team)] : neutralFlag
            (pole.children.first as? ModelEntity)?.model?.materials = [material]
        }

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
    @State private var dragStart: (Float, Float)?
    @State private var zoomStart: Float?

    var body: some View {
        RealityView { content in
            content.add(model.table.root)
            ReplaySpaceView.updates = content.subscribe(to: SceneEvents.Update.self) { event in
                let dt = event.deltaTime
                MainActor.assumeIsolated { ReplayModel.shared.tick(dt) }
            }
            replayLog("[replay] the map is in the room")
        }
        .gesture(DragGesture(minimumDistance: 4).targetedToAnyEntity()
            .onChanged { value in
                let start = dragStart ?? (model.table.yaw, model.table.tilt)
                if dragStart == nil { dragStart = start }
                model.table.yaw = start.0 + Float(value.translation.width) * 0.006
                model.table.tilt = min(max(start.1 + Float(value.translation.height) * 0.004, -0.2), 1.3)
                model.table.applyView()
            }
            .onEnded { _ in dragStart = nil })
        .simultaneousGesture(MagnifyGesture().targetedToAnyEntity()
            .onChanged { value in
                let start = zoomStart ?? model.table.zoom
                if zoomStart == nil { zoomStart = start }
                model.table.zoom = min(max(start * Float(value.magnification), 1), 8)
                model.table.applyView()
            }
            .onEnded { _ in zoomStart = nil })
        .simultaneousGesture(SpatialTapGesture().targetedToAnyEntity()
            .onEnded { value in
                let point = value.convert(value.location3D, from: .local, to: model.table.gestureTarget)
                model.table.focus(on: point)
            })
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
                Button("Recenter") { model.table.resetView() }
                Button("Recordings") { model.backToList() }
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
