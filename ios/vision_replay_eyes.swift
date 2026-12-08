// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.7): the first-person window. A second window shows the battle through the followed
// player's eyes: a RealityRenderer draws a copy of the table's map (terrain, water, buildings, flags, and
// the soldiers' and vehicles' models, sharing the table's meshes and materials) from the player's eye
// into a DrawableQueue texture, 1280x720 at up to 30 frames a second, shown on a plane in the window.
// On foot the eye is at the soldier's camera height (1.65 m, SoldierCameraDefinition) looking where the
// soldier faces; in a vehicle it rides 2.2 m above the vehicle's origin with the vehicle's full pose.
// 0.22.8: the copies move as the table's do: each vehicle's turrets, guns, wheels and propeller levels ("part:" entities,
// posed on the table by ReplayModelAnimator) and each soldier's skeleton (the skinned entity's joints) are copied every
// frame; the ground is the table's new chunked ground (copied whole with "terrain"); trees within 40 m of the eye sway
// as the game sways them (the swaying material's SwayTime and SwayCentre, set every frame drawn); the trees' leaf cards
// face the eye by themselves (their material reads the camera drawing them: this renderer's, here).
// 0.22.9: a camera window (docs/superpowers/specs/2026-12-08-replay-table-0229-design.md, section 3; the maths in
// src/replay_camera.hpp through replay_bridge.h). A picker chooses the view, remembered:
// - First person as Skandia's replay viewer has it (bfstats tools/bf1942-models/viewer, replay-camera.js; MIT): on foot
//   the eye 0.65 / 0.12 / -0.7 m along his body's up from his recorded origin by his stance, eased over 0.2 s; the look his
//   body turned by the recorded torso twist x 3 and raised by the aim pitch x 2.5 (Skandia's factors), laid onto his own
//   rounds within 0.25 s; the game's lens (57.3 degrees, near 0.2 m), easing to his weapon's zoomFov while he zooms. In a
//   vehicle the eye is his seat's Camera node, and the driver sees the vehicle's cockpit where it has one (near 0.1 m).
// - Chase: the game's mode 12 (vehicle_seat.cpp), 1.2 radii behind the seat's Camera node; on foot 3.6 m, at his eye.
// - Orbit: Skandia's; a drag on the picture turns and tilts it, a pinch zooms, a double tap puts it behind again.
// - Fly-by: the game's for vehicles; on foot a point 8 m ahead and 3 aside, renewed 20 m past it.
// The followed player's own model shows in every view but his first person on foot. The picture is drawn at the window's
// own pixels (2560 x 1440 at most) up to 60 times a second while playing; the far plane is the level's view distance or
// fog end (whichever is further) x 1.05, with the level's own sky dome just inside it.
// The weapon (another module, wired by the integrator): `viewModelUpdate` is called every frame drawn with the
// "viewmodel anchor" entity (a child of the eye's camera), `viewModelReset` when the window's world is rebuilt or closed.
import Foundation
import Metal
import QuartzCore
import RealityKit
import SwiftUI
import UIKit

// Frames handed to the GPU and not yet finished: at most one, so the main thread never waits for a drawable.
final class ReplayEyesFrames: @unchecked Sendable {
    private let lock = NSLock()
    private var inFlight = 0
    private var since: CFTimeInterval = 0

    func tryBegin(now: CFTimeInterval) -> Bool {
        lock.lock(); defer { lock.unlock() }
        if inFlight > 0 && now - since < 1 { return false } // a frame lost for a second does not stop the view
        inFlight = 1
        since = now
        return true
    }

    func end() {
        lock.lock(); defer { lock.unlock() }
        inFlight = max(inFlight - 1, 0)
    }
}

// The camera window's views (0.22.9), in the picker's order.
enum ReplayCameraMode: Int, CaseIterable, Identifiable {
    case firstPerson = 0, chase, orbit, flyby
    var id: Int { rawValue }
    var title: String {
        switch self {
        case .firstPerson: return "First person"
        case .chase: return "Chase"
        case .orbit: return "Orbit"
        case .flyby: return "Fly-by"
        }
    }
}

@MainActor
final class ReplayEyes: ObservableObject {
    static let shared = ReplayEyes()

    // The weapon in first person (0.22.9), set by the viewmodel module. viewModelUpdate is called every frame drawn,
    // just before it is drawn: anchor, the "viewmodel anchor" entity (a child of the eye's camera: its frame is the
    // camera's, looking down -z); pid, the followed player; t, the replay's time; now, CACurrentMediaTime(); worldFov,
    // the eye's vertical field of view in radians (the game's FOV scalar: 1.0 unzoomed, less while zoomed); visible,
    // true only in first person on foot. viewModelReset: the window's world was rebuilt or closed (drop what hangs
    // from the old anchor; a new anchor comes with the next update).
    static var viewModelUpdate: ((_ anchor: Entity, _ pid: Int32, _ t: Double, _ now: Double, _ worldFov: Float, _ visible: Bool) -> Void)?
    static var viewModelReset: (() -> Void)?

    // The view, remembered (0.22.9).
    @Published var mode: ReplayCameraMode = ReplayCameraMode(rawValue: UserDefaults.standard.integer(forKey: "replayCameraView")) ?? .firstPerson {
        didSet {
            guard mode != oldValue else { return }
            UserDefaults.standard.set(mode.rawValue, forKey: "replayCameraView")
            restartViews()
            replayLog("[replay] eyes: \(mode.title)")
        }
    }

    // The control panel's "First person" switch: on opens the window, off closes it; closing the window
    // with its own close button turns it off.
    @Published var enabled = false {
        didSet {
            guard enabled != oldValue, !syncing else { return }
            if enabled { ReplayEyesWindow.open() } else { ReplayEyesWindow.close() }
        }
    }
    @Published private(set) var followedName: String? // the followed player's name, top left
    @Published private(set) var hint: String?         // across the picture when there is nobody to look through
    @Published private(set) var note: String?         // beside the name ("not on the battlefield right now")

    // The picture's pixels (0.22.9): the window's picture area at the display's scale, 2560 x 1440 at most; a new size
    // is taken a moment after the window stops changing.
    private var pixelWidth = 1280, pixelHeight = 720
    private var wantedWidth = 1280, wantedHeight = 720
    private var wantedSince: CFTimeInterval = 0
    static let skyColour = UIColor(red: 0.62, green: 0.75, blue: 0.88, alpha: 1)
    private let lens: OBRCameraConstants = { var c = OBRCameraConstants(); openbf42ReplayCameraConstants(&c); return c }()

    // The map's own (0.22.9, ReplayModel hands them over while the map is built): the ground and water under the
    // cameras, the far plane's distances and the level's sky dome.
    private var ground: OpaquePointer?
    private var viewDistance: Float = 500, mapFogEnd: Float = 500
    private var skyMesh: MeshResource?
    private var skyMaterials: [UnlitMaterial] = []
    private var skyHeight: Float = 0, skyRadius: Float = 0
    // The dome round the eye with its nearest point at the view distance (0.22.9 review: scaled by its furthest point, a
    // dome with a height offset came in front of distant hills and planes), and the far plane out to its furthest point.
    private var skyScale: Float {
        skyRadius > 1 ? max(viewDistance, mapFogEnd) / max(skyRadius - abs(skyHeight), skyRadius * 0.25) : 0
    }
    private var farPlane: Float {
        let far = openbf42ReplayFarPlane(viewDistance, mapFogEnd)
        return sky != nil && skyRadius > 1 ? max(far, skyScale * (skyRadius + abs(skyHeight)) * 1.01) : far
    }
    // How far a view may stand from the one followed (0.22.9 review): an orbit of a carrier or a B-17 pinched far out
    // fell behind the sky and past the far plane.
    private var viewReach: Float { 0.8 * max(viewDistance, mapFogEnd) }
    private var sky: Entity?
    private var viewModelAnchor: Entity?
    // The weapon's own pass (0.22.9 review): as the game draws its first-person view, over the finished picture with a
    // depth of its own, so a wall or sandbags a metre away never cut the gun. Its camera follows the eye.
    private var weaponRenderer: RealityRenderer?
    private var weaponEye: PerspectiveCamera?
    private var weaponLens: Float = 0

    // The views' own state (0.22.9): the chase's eased offset, the fly-by's point, the orbit's angles (targets and eased).
    private var chase = OBRChase()
    private var flyby = OBRFlyby()
    private var orbitYaw: Float = 0, orbitPitch: Float = 0.35, orbitZoom: Float = 1
    private var easedYaw: Float = 0, easedPitch: Float = 0.35, easedZoom: Float = 1
    private var orbitAimed = false
    private var dragFrom: (yaw: Float, pitch: Float)?
    private var pinchFrom: Float?
    private var lastInteraction: CFTimeInterval = -10
    private var viewSubject: (pid: Int32, key: UInt32)?
    private var currentFov: Float = 57.2958
    private var cameraLens = SIMD3<Float>(0, 0, 0) // near, far, field of view now on the camera
    private var viewSettled = false // the last frame drawn moved nothing
    private var loggedView = ""

    private var syncing = false
    private var windowCount = 0
    fileprivate var dismissAction: (() -> Void)?
    fileprivate var requestedAt: CFTimeInterval = 0
    var isWindowOpen: Bool { windowCount > 0 }

    // What the window shows.
    private var texture: TextureResource?
    private var drawables: TextureResource.DrawableQueue?
    private var screenEntity: ModelEntity?
    private struct Format { let pixelFormat: MTLPixelFormat; let usage: MTLTextureUsage; let name: String }
    // Half floats first (RealityKit renders in linear light); 8-bit sRGB if the renderer refuses them.
    private static let formats = [
        Format(pixelFormat: .rgba16Float, usage: [.renderTarget, .shaderRead, .shaderWrite], name: "RGBA16F"),
        Format(pixelFormat: .bgra8Unorm_srgb, usage: [.renderTarget, .shaderRead], name: "BGRA8 sRGB"),
    ]
    private var formatIndex = 0
    private var failures = 0
    private var gaveUp = false

    // The eye's own scene.
    private var renderer: RealityRenderer?
    private var retired: [RealityRenderer] = [] // kept a moment after a stop, while a frame may still be drawing
    private var camera: PerspectiveCamera?
    private var eyeWorld: Entity?
    private var environment: EnvironmentResource?
    private weak var sourceTerrain: Entity?      // the table's terrain this copy was made from
    private var builtLightmaps = true
    private let frames = ReplayEyesFrames()
    private var rendered = 0
    private var loggedNoDrawable = false

    // The table's markers, mirrored: one copy of each marker's model (never the dots and rings).
    // parts (0.22.8): the model's moving parts, table entity beside its copy; skinned: a soldier's skinned entity and copy.
    private struct MarkerCopy {
        let source: Entity; let copy: Entity; let soldier: Bool
        var parts: [(source: Entity, copy: Entity)] = []
        var skinned: (source: ModelEntity, copy: ModelEntity)?
    }
    private var markerCopies: [UInt32: MarkerCopy] = [:]
    // The table's other moving or switchable parts: water sheets, flags, tracers.
    private enum SimpleKind { case flag, sheet, tracer, other }
    private struct SimpleCopy { let source: Entity; let copy: Entity; let kind: SimpleKind }
    private var simpleCopies: [ObjectIdentifier: SimpleCopy] = [:]
    private var slowSync: CFTimeInterval = 0

    // Surfaces with the game's lighting material, for the fog seen from the eye.
    private struct LitCopy { let entity: Entity; var material: ShaderGraphMaterial }
    private var litCopies: [LitCopy] = []
    private var swayCopies: [Int] = [] // 0.22.8: the swaying trees' places in litCopies
    private var fogApplied: Bool?
    private var fogCentre = SIMD3<Float>(0, 0, 0)
    private var fogClock: CFTimeInterval = 0
    private var fogStart: Float = 75, fogEnd: Float = 500, fogColour = SIMD3<Float>(1, 1, 1)

    // The eye as last drawn (0.22.9: not eased: the recording's poses and aim are eased into each next record already).
    private var hasEye = false
    private var eyePos = SIMD3<Float>(0, 0, 0)
    private var eyeRot = simd_quatf(angle: 0, axis: [0, 1, 0])
    private var eyePid: Int32?
    private var eyeOnFoot = true

    // Pacing.
    private var frameScheduled = false
    private var lastFrame: CFTimeInterval = 0
    private var lastRender: CFTimeInterval = 0
    private var lastStartTry: CFTimeInterval = -10
    private var lastFrameTime: Double = -1
    private var lastFramePid: Int32?
    private var labelPid: Int32?

    private init() {}

    // MARK: Called by the replay

    // Every frame, from ReplayModel.tick (before its early returns). Cheap when the window is closed.
    func update() {
        let model = ReplayModel.shared
        refreshLabels(model)
        guard windowCount > 0, model.phase == .playing else {
            if renderer != nil { stop() }
            return
        }
        let table = model.table
        let terrain = table.world.children.first(where: { $0.name == "terrain" })
        if renderer != nil && (terrain == nil || terrain !== sourceTerrain || table.lightmapsEnabled != builtLightmaps) {
            replayLog("[replay] eyes: the map changed, copying it again")
            stop()
        }
        guard terrain != nil, model.following != nil, !gaveUp, !frameScheduled else { return }
        // 0.22.9: up to 60 frames a second while playing or while the orbit is being moved, else 30.
        let now = CACurrentMediaTime()
        let busy = model.playing || now - lastInteraction < 1
        guard now - lastFrame >= (busy ? 1.0 / 60.0 : 1.0 / 30.0) - 0.004 else { return }
        // Drawn just after the room's own update has finished, not inside it.
        frameScheduled = true
        Task { @MainActor in ReplayEyes.shared.frame() }
    }

    // A new map was built or the replay was unloaded: the copy is made again when it is next needed.
    // 0.22.9: the map's ground and sky go too (prepare(map:) brings the next map's).
    func reset() {
        stop()
        gaveUp = false
        failures = 0
        if formatIndex >= ReplayEyes.formats.count { formatIndex = 0 }
        hasEye = false
        eyePid = nil
        releaseMap()
        restartViews()
    }

    // The next map's ground, far plane and sky (0.22.9), from ReplayModel while the map is built (it is freed after).
    func prepare(map: OpaquePointer) async {
        releaseMap()
        ground = openbf42ReplayMapCameraGround(map)
        viewDistance = openbf42ReplayMapViewDistance(map)
        var fogStart: Float = 75, fogEnd: Float = 500, r: Float = 1, g: Float = 1, b: Float = 1
        openbf42ReplayMapFog(map, &fogStart, &fogEnd, &r, &g, &b)
        mapFogEnd = fogEnd
        var info = OBRSkyInfo()
        openbf42ReplayMapSky(map, &info)
        guard info.parts > 0, info.radius > 1 else {
            replayLog("[replay] eyes: the level has no sky dome here; its sky colour stands in (far plane \(Int(openbf42ReplayFarPlane(viewDistance, mapFogEnd))) m)")
            return
        }
        var descriptors: [MeshDescriptor] = []
        var materials: [UnlitMaterial] = []
        var textures: [Int: TextureResource] = [:] // by the picture's address: parts can share one
        for p in 0..<Int(info.parts) {
            var vertexCount: UInt32 = 0, indexCount: UInt32 = 0
            openbf42ReplayMapSkyPart(map, Int32(p), &vertexCount, &indexCount)
            let n = Int(vertexCount), count = Int(indexCount)
            guard n > 0, count >= 3, let positions = openbf42ReplayMapSkyPositions(map, Int32(p)),
                  let uv = openbf42ReplayMapSkyUVs(map, Int32(p)), let indices = openbf42ReplayMapSkyIndices(map, Int32(p)) else { continue }
            var material = UnlitMaterial(applyPostProcessToneMap: false)
            material.faceCulling = .none // the game draws its sky without culling
            var w: UInt32 = 0, h: UInt32 = 0
            if let pixels = openbf42ReplayMapSkyTexture(map, Int32(p), &w, &h), w > 0, h > 0 {
                let address = Int(bitPattern: pixels)
                if textures[address] == nil {
                    textures[address] = try? await ReplayTable.texture(pixels, width: Int(w), height: Int(h), alpha: false)
                }
                if let texture = textures[address] { material.color = .init(tint: .white, texture: .init(texture)) }
            } else {
                material.color = .init(tint: ReplayEyes.skyColour)
            }
            var descriptor = MeshDescriptor(name: "replay eyes sky \(p)")
            descriptor.positions = MeshBuffers.Positions((0..<n).map { SIMD3<Float>(positions[3 * $0], positions[3 * $0 + 1], positions[3 * $0 + 2]) })
            descriptor.textureCoordinates = MeshBuffers.TextureCoordinates((0..<n).map { SIMD2<Float>(uv[2 * $0], 1 - uv[2 * $0 + 1]) }) // v runs down the game's pictures
            descriptor.primitives = .triangles(Array(UnsafeBufferPointer(start: indices, count: count)))
            descriptor.materials = .allFaces(UInt32(materials.count))
            descriptors.append(descriptor)
            materials.append(material)
        }
        do {
            guard !descriptors.isEmpty else { throw NSError(domain: "Replay", code: 3, userInfo: [NSLocalizedDescriptionKey: "no parts"]) }
            skyMesh = try await MeshResource(from: descriptors)
            skyMaterials = materials
            skyHeight = info.heightOffset
            skyRadius = info.radius
            replayLog("[replay] eyes: the level's sky dome (\(descriptors.count) parts, \(textures.count) pictures, radius \(Int(info.radius)) m); far plane "
                      + "\(Int(openbf42ReplayFarPlane(viewDistance, mapFogEnd))) m (view distance \(Int(viewDistance)) m, fog end \(Int(mapFogEnd)) m)")
        } catch {
            skyMesh = nil
            skyMaterials = []
            replayLog("[replay] eyes: no sky dome (\(error.localizedDescription)); its sky colour stands in")
        }
    }

    private func releaseMap() {
        if let ground { openbf42ReplayFreeCameraGround(ground) }
        ground = nil
        skyMesh = nil
        skyMaterials = []
        skyHeight = 0
        skyRadius = 0
        viewDistance = 500
        mapFogEnd = 500
    }

    // A new view, player or vehicle: the chase starts behind, the fly-by picks a new point, the orbit goes behind.
    private func restartViews() {
        chase = OBRChase()
        flyby = OBRFlyby()
        orbitAimed = false
        orbitPitch = lens.orbitStartPitch
        orbitZoom = 1
        dragFrom = nil
        pinchFrom = nil
        viewSubject = nil
        lastFrameTime = -1 // drawn again even while paused
    }

    // Lets go of the copied scene and its renderer (the window's texture stays while the window is open).
    func stop() {
        let wasRunning = renderer != nil
        for pass in [renderer, weaponRenderer].compactMap({ $0 }) { // the world's and the weapon's
            pass.entities.removeAll()
            retired.append(pass)
            Task { @MainActor in
                try? await Task.sleep(nanoseconds: 2_000_000_000)
                let eyes = ReplayEyes.shared
                if !eyes.retired.isEmpty { eyes.retired.removeFirst() }
            }
        }
        renderer = nil
        weaponRenderer = nil
        weaponEye = nil
        weaponLens = 0
        camera = nil
        eyeWorld = nil
        sourceTerrain = nil
        markerCopies = [:]
        simpleCopies = [:]
        litCopies = []
        swayCopies = []
        fogApplied = nil
        hasEye = false
        lastFramePid = nil
        lastFrameTime = -1
        sky = nil
        cockpits = [:]
        cameraLens = SIMD3<Float>(0, 0, 0)
        if viewModelAnchor != nil {
            viewModelAnchor = nil
            ReplayEyes.viewModelReset?() // 0.22.9: what hung from the old anchor goes with this world
        }
        if wasRunning { replayLog("[replay] eyes: stopped") }
    }

    // MARK: The window

    fileprivate func windowAppeared(dismiss: @escaping () -> Void) {
        windowCount += 1
        dismissAction = dismiss
        requestedAt = 0
        gaveUp = false
        failures = 0
        if formatIndex >= ReplayEyes.formats.count { formatIndex = 0 }
        if !enabled { syncing = true; enabled = true; syncing = false }
        refreshLabels(ReplayModel.shared)
        replayLog("[replay] eyes: window open")
    }

    fileprivate func windowDisappeared() {
        windowCount = max(windowCount - 1, 0)
        guard windowCount == 0 else { return }
        dismissAction = nil
        stop()
        screenEntity = nil
        drawables = nil
        texture = nil
        if enabled { syncing = true; enabled = false; syncing = false }
        replayLog("[replay] eyes: window closed")
    }

    fileprivate func windowFailed() {
        requestedAt = 0
        if enabled && windowCount == 0 { syncing = true; enabled = false; syncing = false }
    }

    // The plane the window shows, with the eye's texture on it (unlit, as the renderer drew it).
    fileprivate func screen() -> Entity {
        var material = UnlitMaterial(applyPostProcessToneMap: false)
        if let texture = ensureTexture() {
            material.color = .init(tint: .white, texture: .init(texture))
        } else {
            material.color = .init(tint: UIColor(white: 0.08, alpha: 1))
        }
        let plane = ModelEntity(mesh: .generatePlane(width: 1, height: 1), materials: [material])
        plane.name = "replay eyes screen"
        plane.position = [0, 0, 0.001] // just in front of the window's surface
        // 0.22.9: the orbit's drag, pinch and double tap land on the picture.
        plane.components.set(CollisionComponent(shapes: [.generateBox(width: 1, height: 1, depth: 0.002)]))
        plane.components.set(InputTargetComponent())
        screenEntity = plane
        return plane
    }

    private func applyScreenMaterial() {
        guard let screenEntity else { return }
        var material = UnlitMaterial(applyPostProcessToneMap: false)
        if let texture {
            material.color = .init(tint: .white, texture: .init(texture))
        } else {
            material.color = .init(tint: UIColor(white: 0.08, alpha: 1))
        }
        screenEntity.model?.materials = [material]
    }

    // 0.22.9: the picture fills the window's picture area (metres), drawn at its own pixels (points x the display's
    // scale, 2560 x 1440 at most), taken half a second after the window stops changing.
    fileprivate func fitScreen(width: Float, height: Float, points: CGSize, scale: CGFloat) {
        guard let screenEntity, width > 0, height > 0 else { return }
        screenEntity.scale = [width, height, 1]
        var w: UInt32 = 0, h: UInt32 = 0
        openbf42ReplayPictureSize(Float(points.width), Float(points.height), Float(scale), &w, &h)
        if Int(w) != wantedWidth || Int(h) != wantedHeight {
            wantedWidth = Int(w)
            wantedHeight = Int(h)
            wantedSince = CACurrentMediaTime()
        }
    }

    // A new size for the picture, once the window has kept it half a second: a new texture and its drawables.
    private func resizeIfWanted(now: CFTimeInterval) {
        guard wantedWidth != pixelWidth || wantedHeight != pixelHeight, now - wantedSince > 0.5, wantedWidth >= 16, wantedHeight >= 16 else { return }
        pixelWidth = wantedWidth
        pixelHeight = wantedHeight
        texture = nil
        drawables = nil
        _ = ensureTexture()
        applyScreenMaterial()
        replayLog("[replay] eyes: the picture is \(pixelWidth)x\(pixelHeight)")
    }

    private func refreshLabels(_ model: ReplayModel) {
        let pid = model.following
        if pid != labelPid || (pid != nil && followedName == nil) {
            labelPid = pid
            let name = pid.flatMap { p in model.playerNames.first(where: { $0.id == p })?.name }
            if name != followedName { followedName = name }
        }
        let text: String?
        if model.phase != .playing { text = "Open a recording to watch a player" }
        else if pid == nil { text = "Follow a player on the map to watch them here" }
        else { text = nil }
        if text != hint { hint = text }
        if pid == nil && note != nil { note = nil }
        if gaveUp && note == nil { note = "the camera view could not start" }
    }

    private func setNote(_ text: String?) {
        let shown = gaveUp ? "the camera view could not start" : text
        if shown != note { note = shown }
    }

    // MARK: The texture

    private func ensureTexture() -> TextureResource? {
        if let texture {
            if drawables == nil { makeQueue() }
            return texture
        }
        guard let image = ReplayEyes.plainImage(width: 16, height: 9, red: 0.08, green: 0.09, blue: 0.11) else {
            replayLog("[replay] eyes: could not make the placeholder picture")
            return nil
        }
        do {
            let made = try TextureResource(image: image, withName: "replay eyes", options: .init(semantic: .color, mipmapsMode: .none))
            texture = made
            makeQueue()
            return made
        } catch {
            replayLog("[replay] eyes: the window's texture could not be made: \(error)")
            return nil
        }
    }

    @discardableResult
    private func makeQueue() -> Bool {
        guard let texture else { return false }
        while formatIndex < ReplayEyes.formats.count {
            let format = ReplayEyes.formats[formatIndex]
            do {
                let descriptor = TextureResource.DrawableQueue.Descriptor(pixelFormat: format.pixelFormat, width: pixelWidth,
                                                                          height: pixelHeight, usage: format.usage,
                                                                          mipmapsMode: .none, timeout: .milliseconds(4))
                let queue = try TextureResource.DrawableQueue(descriptor)
                queue.allowsNextDrawableTimeout = true
                texture.replace(withDrawables: queue)
                drawables = queue
                loggedNoDrawable = false
                replayLog("[replay] eyes: \(pixelWidth)x\(pixelHeight) \(format.name) drawables")
                return true
            } catch {
                replayLog("[replay] eyes: no \(format.name) drawables: \(error)")
                formatIndex += 1
            }
        }
        gaveUp = true
        replayLog("[replay] eyes: no drawable format works, the first-person view is off")
        return false
    }

    private var formatName: String {
        formatIndex < ReplayEyes.formats.count ? ReplayEyes.formats[formatIndex].name : "none"
    }

    // MARK: The eye's scene

    @discardableResult
    func start() -> Bool {
        if renderer != nil { return true }
        let table = ReplayModel.shared.table
        guard let terrain = table.world.children.first(where: { $0.name == "terrain" }) else { return false }
        guard ensureTexture() != nil, drawables != nil else { return false }
        let made: RealityRenderer
        do {
            made = try RealityRenderer()
        } catch {
            replayLog("[replay] eyes: RealityRenderer failed: \(error)")
            return false
        }
        made.cameraSettings.colorBackground = .color(ReplayEyes.skyColour.cgColor)
        made.cameraSettings.isToneMappingEnabled = false // the game's colours as the table shows them
        made.cameraSettings.antialiasing = .multisample4X
        // The soldiers and vehicles use lit materials: a soft sky-and-ground light for them (no light entities).
        if environment == nil { environment = ReplayEyes.makeEnvironment() }
        if let sky = environment {
            made.lighting.resource = sky
            made.lighting.intensityExponent = 0.5
        }

        // The static map: terrain and buildings, cloned (meshes and materials are shared with the table).
        let world = Entity()
        world.name = "replay eyes world"
        var parts = 0
        for child in table.world.children where child.name == "terrain" || child.name == "statics" {
            let copy = child.clone(recursive: true)
            copy.components.remove(CollisionComponent.self)
            copy.components.remove(InputTargetComponent.self)
            world.addChild(copy)
            parts += max(copy.children.count, 1) // 0.22.8: the terrain is chunks too
        }
        litCopies = []
        collectLit(world)
        // 0.22.9: by the parameter's name (a value never set may read back as nil, which left no tree swaying here).
        swayCopies = litCopies.indices.filter { litCopies[$0].material.parameterNames.contains("SwayTime") }
        if let first = litCopies.first?.material {
            if case .float(let v)? = first.getParameter(name: "FogStart") { fogStart = v }
            if case .float(let v)? = first.getParameter(name: "FogEnd") { fogEnd = v }
            if case .simd3Float(let v)? = first.getParameter(name: "FogColor") { fogColour = v }
        }
        fogApplied = nil

        // 0.22.9: the game's lens, and the far plane at the level's view distance or fog end.
        let eye = PerspectiveCamera()
        let far = farPlane
        currentFov = lens.worldFov
        eye.camera = PerspectiveCameraComponent(near: lens.footNear, far: far, fieldOfViewInDegrees: lens.worldFov, fieldOfViewOrientation: .vertical)
        cameraLens = SIMD3<Float>(lens.footNear, far, lens.worldFov)
        // The weapon's place (0.22.9): the viewmodel module hangs the first-person arms and weapon from it.
        let anchor = Entity()
        anchor.name = "viewmodel anchor"
        if let pass = try? RealityRenderer() {
            pass.cameraSettings.colorBackground = .outputTexture() // drawn over the world's picture
            pass.cameraSettings.isToneMappingEnabled = false
            pass.cameraSettings.antialiasing = .multisample4X
            if let light = environment { pass.lighting.resource = light; pass.lighting.intensityExponent = 0.5 }
            let weaponCamera = PerspectiveCamera()
            weaponCamera.addChild(anchor)
            pass.entities.append(weaponCamera)
            pass.activeCamera = weaponCamera
            weaponRenderer = pass
            weaponEye = weaponCamera
            weaponLens = 0
        } else {
            eye.addChild(anchor) // no second renderer: the weapon is drawn with the world
            replayLog("[replay] eyes: no pass of its own for the weapon; it is drawn with the world")
        }
        made.entities.append(world)
        made.entities.append(eye)
        // The level's own sky (0.22.9), kept round the eye just inside the far plane.
        if let skyMesh, !skyMaterials.isEmpty {
            let dome = ModelEntity(mesh: skyMesh, materials: skyMaterials)
            dome.name = "replay eyes sky"
            made.entities.append(dome)
            sky = dome
        }
        made.activeCamera = eye
        viewModelAnchor = anchor

        renderer = made
        camera = eye
        eyeWorld = world
        sourceTerrain = terrain
        builtLightmaps = table.lightmapsEnabled
        markerCopies = [:]
        simpleCopies = [:]
        hasEye = false
        rendered = 0
        replayLog("[replay] eyes: started (\(parts) map parts, \(litCopies.count) with the game's lighting, \(swayCopies.count) swaying, \(formatName), "
                  + "\(pixelWidth)x\(pixelHeight), far plane \(Int(far)) m, \(sky != nil ? "the level's sky" : "the sky colour"))")
        return true
    }

    private func collectLit(_ entity: Entity) {
        if let model = entity.components[ModelComponent.self], model.materials.count == 1,
           let material = model.materials.first as? ShaderGraphMaterial {
            litCopies.append(LitCopy(entity: entity, material: material))
        }
        for child in entity.children { collectLit(child) }
    }

    // One frame: follow the table, place the camera for the chosen view (0.22.9), draw.
    private func frame() {
        frameScheduled = false
        let model = ReplayModel.shared
        guard windowCount > 0, model.phase == .playing, let pid = model.following, !gaveUp else { return }
        let now = CACurrentMediaTime()
        let dt = Float(min(max(now - lastFrame, 1.0 / 120.0), 0.25))
        lastFrame = now
        resizeIfWanted(now: now)
        if renderer == nil {
            guard now - lastStartTry > 3 else { return }
            lastStartTry = now
            guard start() else { return }
        }
        guard let activeRenderer = renderer, let eye = camera else { return }
        let table = model.table
        let t = model.time
        let replay = table.animator?.replay, models = table.animator?.models

        // Paused, still and untouched: twice a second is enough (the Look switches still show), unless trees sway or flags wave in view
        // (they sway in real time, as in the game, so they keep the full rate).
        let still = swayCopies.isEmpty && !ReplayFlagModels.waving ? 0.5 : 1.0 / 30.0 // and while a flag waves
        if viewSettled && !model.playing && t == lastFrameTime && pid == lastFramePid && now - lastInteraction > 1 && now - lastRender < still { return }

        // Who is followed, and on what.
        guard let key = table.riderObject[pid], let marker = table.markers[key] else {
            setNote("not on the battlefield right now")
            guard hasEye, eyePid == pid else { return } // nothing of theirs to show yet
            if t == lastFrameTime && pid == lastFramePid && now - lastRender < 0.5 { return }
            mirror(table, now: now)
            draw(activeRenderer, pid: pid, t: t, now: now, viewModel: false)
            return
        }
        setNote(nil)
        mirror(table, now: now) // the copies first: a seat's camera rides on its vehicle's copy

        // His origin and body, on foot or in a vehicle, its size and its speed (from the recorded positions).
        let body = marker.children.first(where: { $0.name == "model" })
        let modelIndex = body != nil ? (table.markerModel[key] ?? -1) : -1
        let onFoot: Bool
        var origin = marker.position // 0.22.9: a model stands on the recorded origin
        // Dead or waiting to spawn (0.22.9): the player looks through their spectator camera, and so does every view.
        let spectating = table.isSpectator(key)
        if spectating {
            onFoot = false
            setNote("watching: dead or waiting to spawn")
        } else if let body {
            // A soldier's model has his skeleton (a stationary gun or a seat drawn alone is as small as a man, not skinned).
            if let models, modelIndex >= 0 { onFoot = openbf42ReplayModelJointCount(models, Int32(modelIndex)) > 0 }
            else if let known = markerCopies[key], known.source === body { onFoot = known.soldier } else { onFoot = ReplayEyes.isSoldier(body) }
        } else {
            // The dots: a soldier is a sphere 8 m across lifted 4 m, a vehicle a block lifted 2 m.
            let e = marker.visualBounds(recursive: false, relativeTo: marker).extents
            onFoot = e.y > 7 && e.x < 9 && e.z < 9
            origin -= SIMD3<Float>(0, onFoot ? 4 : 2, 0)
        }
        let bodyRotation = marker.orientation
        let forward = bodyRotation.act([0, 0, -1]), up = bodyRotation.act([0, 1, 0])
        var velocity = SIMD3<Float>(0, 0, 0)
        if let replay {
            var vx: Float = 0, vy: Float = 0, vz: Float = 0
            if openbf42ReplayObjectVelocity(replay, key, t, &vx, &vy, &vz) != 0 { velocity = SIMD3<Float>(vx, vy, -vz) }
        }
        var radius: Float = 0
        if let models, modelIndex >= 0 { radius = openbf42ReplayModelRadius(models, Int32(modelIndex)) }
        if !onFoot && !(radius > 0.5) { radius = body.map { $0.visualBounds(recursive: true, relativeTo: $0).boundingRadius } ?? 4 }
        var seat = OBRPlayerSeat()
        let seated = replay.map { openbf42ReplayPlayerSeat($0, pid, t, &seat) != 0 } ?? false
        // The driver's seat is the vehicle drawn (or a seat drawn on its own).
        let driver = !onFoot && (!seated || seat.seat == key || seat.seat == seat.root)

        // A new player, vehicle or way of being there: the views start over from behind him.
        let fresh = !hasEye || viewSubject?.pid != pid || viewSubject?.key != key || onFoot != eyeOnFoot
        if fresh {
            chase = OBRChase()
            flyby = OBRFlyby()
            orbitAimed = false
            viewSubject = (pid, key)
        }

        // His eyes on foot (by his stance, along his body's up); the seat's Camera node in a vehicle.
        var look = OBREyeLook()
        look.lift = 0.65; look.item = -1
        var footEye = origin + up * 0.65
        if onFoot {
            if let replay { _ = openbf42ReplayEyeLook(replay, key, t, &look) }
            footEye = ReplayEyes.vec(openbf42ReplayEyePosition(ReplayEyes.vec(origin), ReplayEyes.quat(bodyRotation), look.lift))
        }
        let seatView = onFoot ? nil : seatCamera(key: key, model: modelIndex, models: models, seat: seated ? seat : nil, driver: driver)
        let anchor = onFoot ? footEye : (seatView?.position ?? marker.position + bodyRotation.act([0, 2.2, 0]))

        var position: SIMD3<Float>
        var rotation: simd_quatf
        var near = lens.footNear
        var fovTarget = lens.worldFov
        if spectating { // what the player saw while out of the fight
            position = marker.position
            rotation = marker.orientation
        } else {
        switch mode {
        case .firstPerson:
            if onFoot {
                position = footEye
                rotation = ReplayEyes.quat(openbf42ReplayViewRotation(ReplayEyes.quat(bodyRotation), look.yaw, look.pitch))
                if look.zoomed != 0, let models, modelIndex >= 0 { // his weapon's lens while he zooms, when it has one
                    fovTarget = openbf42ReplayZoomFovDegrees(openbf42ReplayModelZoomFov(models, Int32(modelIndex), look.item))
                }
            } else {
                position = anchor
                rotation = seatView?.rotation ?? bodyRotation
                near = lens.seatNear
            }
        case .chase:
            let distance = openbf42ReplayChaseDistance(onFoot ? 1 : 0, radius)
            position = ReplayEyes.vec(openbf42ReplayChaseEye(ground, &chase, 0, dt, ReplayEyes.vec(anchor), ReplayEyes.vec(forward), ReplayEyes.vec(up),
                                                             ReplayEyes.vec(velocity), distance))
            rotation = ReplayEyes.quat(openbf42ReplayLookAt(ReplayEyes.vec(position), ReplayEyes.vec(anchor)))
        case .orbit:
            let target = ReplayEyes.vec(openbf42ReplayOrbitTarget(onFoot ? 1 : 0, ReplayEyes.vec(origin), radius))
            if !orbitAimed { // the first sight of him: behind him, as the game's own third-person view starts
                orbitYaw = openbf42ReplayHeadingOf(ReplayEyes.vec(forward))
                easedYaw = orbitYaw
                easedPitch = orbitPitch
                easedZoom = orbitZoom
                orbitAimed = true
            }
            easedYaw = openbf42ReplayOrbitEase(easedYaw, orbitYaw, dt)
            easedPitch = openbf42ReplayOrbitEase(easedPitch, orbitPitch, dt)
            easedZoom = openbf42ReplayOrbitEase(easedZoom, orbitZoom, dt)
            let distance = min(openbf42ReplayOrbitDistance(openbf42ReplayOrbitBase(onFoot ? 1 : 0, radius), easedZoom), viewReach)
            position = ReplayEyes.vec(openbf42ReplayOrbitEye(ground, ReplayEyes.vec(target), easedYaw, easedPitch, distance))
            rotation = ReplayEyes.quat(openbf42ReplayLookAt(ReplayEyes.vec(position), ReplayEyes.vec(target)))
        case .flyby:
            position = ReplayEyes.vec(openbf42ReplayFlybyEye(ground, &flyby, onFoot ? 1 : 0, t, ReplayEyes.vec(anchor), ReplayEyes.vec(forward),
                                                             ReplayEyes.vec(velocity), radius))
            let lead = position - anchor
            if simd_length(lead) > viewReach { position = anchor + lead * (viewReach / simd_length(lead)) }
            rotation = ReplayEyes.quat(openbf42ReplayLookAt(ReplayEyes.vec(position), ReplayEyes.vec(anchor)))
        }

        } // the views

        // His own model shows in every view but his first person on foot; the driver sees his cockpit from inside.
        if let copy = markerCopies[key]?.copy {
            if mode == .firstPerson && onFoot { copy.isEnabled = false } // the eye is inside his head
            if mode == .firstPerson && !onFoot && driver { showCockpit(key: key, copy: copy, model: modelIndex, models: models) }
        }

        // The lens: the game's, the weapon's zoom eased in; the far plane at the level's view distance or fog end.
        currentFov = fresh ? fovTarget : openbf42ReplayEaseFov(currentFov, fovTarget, dt)
        let far = farPlane
        let wanted = SIMD3<Float>(near, far, currentFov)
        if wanted != cameraLens {
            cameraLens = wanted
            eye.camera = PerspectiveCameraComponent(near: near, far: far, fieldOfViewInDegrees: currentFov, fieldOfViewOrientation: .vertical)
        }
        viewSettled = !fresh && simd_distance(position, eyePos) < 0.002 && abs(simd_dot(rotation.vector, eyeRot.vector)) > 0.99999
            && currentFov == fovTarget
        eyePos = position
        eyeRot = rotation
        hasEye = true
        eyePid = pid
        eyeOnFoot = onFoot
        eye.transform = Transform(scale: [1, 1, 1], rotation: rotation, translation: position)
        if let weaponEye { // the weapon's pass sees from the same place, through the same lens
            weaponEye.transform = eye.transform
            if weaponLens != currentFov {
                weaponLens = currentFov
                weaponEye.camera = PerspectiveCameraComponent(near: 0.05, far: 20, fieldOfViewInDegrees: currentFov, fieldOfViewOrientation: .vertical)
            }
        }
        if let sky, skyRadius > 1 { // the dome round the eye, its nearest point at the view distance (see skyScale)
            let s = skyScale
            sky.transform = Transform(scale: SIMD3<Float>(repeating: s), rotation: simd_quatf(ix: 0, iy: 0, iz: 0, r: 1),
                                      translation: position + SIMD3<Float>(0, skyHeight * s, 0))
        }
        if fresh || loggedView != "\(mode.rawValue) \(onFoot) \(spectating)" {
            loggedView = "\(mode.rawValue) \(onFoot) \(spectating)"
            replayLog("[replay] eyes: \(mode.title) " + (spectating ? "through the spectator camera" : onFoot ? "on foot" : (driver ? "driving" : "in a seat"))
                      + " (pid \(pid), object \(key), model \(modelIndex), radius \(String(format: "%.1f", radius)) m"
                      + (onFoot ? "" : ", " + (seatView != nil ? "the seat's camera" : "no camera node: 2.2 m over the vehicle")) + ")")
        }
        draw(activeRenderer, pid: pid, t: t, now: now, viewModel: mode == .firstPerson && onFoot)
    }

    // Sway, fog, the weapon's hook and the picture, for the eye as placed.
    private func draw(_ renderer: RealityRenderer, pid: Int32, t: Double, now: CFTimeInterval, viewModel visible: Bool) {
        updateSway(eye: eyePos, now: now)
        updateFog(renderer, eye: eyePos, now: now)
        let anchor = viewModelAnchor, fov = currentFov * .pi / 180
        render(renderer, now: now) {
            if let anchor { ReplayEyes.viewModelUpdate?(anchor, pid, t, now, fov, visible) }
        }
        lastFrameTime = t
        lastFramePid = pid
        lastRender = now
    }

    // The seat's Camera node in the eye's world (0.22.9): the passenger's own seat's, the driver's for the driver (or when
    // the seat's is not known), else the vehicle's first; riding on the part it hangs from (a turret turns it).
    private func seatCamera(key: UInt32, model: Int, models: OpaquePointer?, seat: OBRPlayerSeat?, driver: Bool)
        -> (position: SIMD3<Float>, rotation: simd_quatf)? {
        guard let models, model >= 0, let copy = markerCopies[key]?.copy else { return nil }
        let count = Int(openbf42ReplayModelCameraCount(models, Int32(model)))
        guard count > 0 else { return nil }
        var chosen = -1
        if !driver, let seat {
            let name = withUnsafePointer(to: seat.seatTemplate) { $0.withMemoryRebound(to: CChar.self, capacity: 64) { String(cString: $0) } }
            if !name.isEmpty {
                for c in 0..<count where String(cString: openbf42ReplayModelCameraSeat(models, Int32(model), Int32(c))) == name { chosen = c; break }
            }
        }
        var info = OBRModelCamera()
        if chosen < 0 {
            for c in 0..<count {
                openbf42ReplayModelCamera(models, Int32(model), Int32(c), &info)
                if info.driver != 0 { chosen = c; break }
            }
        }
        openbf42ReplayModelCamera(models, Int32(model), Int32(max(chosen, 0)), &info)
        var part: Entity = copy
        if info.group > 0, let found = copy.findEntity(named: ReplayModelAnimator.partName(models, model: model, group: Int(info.group))) { part = found }
        let local = Transform(scale: [1, 1, 1], rotation: simd_quatf(ix: info.qx, iy: info.qy, iz: info.qz, r: info.qw),
                              translation: SIMD3<Float>(info.x, info.y, info.z)).matrix
        let world = part.transformMatrix(relativeTo: nil) * local
        let axes = simd_float3x3(columns: (simd_normalize(SIMD3<Float>(world.columns.0.x, world.columns.0.y, world.columns.0.z)),
                                           simd_normalize(SIMD3<Float>(world.columns.1.x, world.columns.1.y, world.columns.1.z)),
                                           simd_normalize(SIMD3<Float>(world.columns.2.x, world.columns.2.y, world.columns.2.z))))
        return (SIMD3<Float>(world.columns.3.x, world.columns.3.y, world.columns.3.z), simd_quatf(axes))
    }

    // The driver's cockpit (0.22.9): the vehicle's seated alternative shown and what it replaces hidden, in his copy only
    // (mirror() puts the table's state back on every part each frame).
    private var cockpits: [UInt32: (copy: Entity, parts: [(entity: Entity, kind: Int32)])] = [:]
    private func showCockpit(key: UInt32, copy: Entity, model: Int, models: OpaquePointer?) {
        if cockpits[key]?.copy !== copy {
            var found: [(entity: Entity, kind: Int32)] = []
            if let models, model >= 0 { ReplayEyes.collectCockpit(copy, model: model, models: models, into: &found) }
            cockpits[key] = (copy, found)
            replayLog("[replay] eyes: model \(model): " + (found.isEmpty ? "no cockpit" : "the cockpit (\(found.filter { $0.kind == 4 }.count) parts inside, "
                      + "\(found.filter { $0.kind == 5 }.count) hidden from inside)"))
        }
        for part in cockpits[key]?.parts ?? [] { part.entity.isEnabled = part.kind == 4 }
    }
    private static func collectCockpit(_ entity: Entity, model: Int, models: OpaquePointer, into found: inout [(entity: Entity, kind: Int32)]) {
        for child in entity.children {
            if child.name.hasPrefix("part:"), let last = child.name.split(separator: ":").last, let group = Int32(last) {
                var info = OBRModelGroup()
                openbf42ReplayModelGroupInfo(models, Int32(model), group, &info)
                if info.kind == 4 || info.kind == 5 { found.append((child, info.kind)) }
            }
            collectCockpit(child, model: model, models: models, into: &found)
        }
    }

    // The orbit's input (0.22.9, Skandia's): a drag turns it 0.005 rad a point and tilts it 0.004, a pinch zooms, a double
    // tap puts it behind him again at its first tilt and distance. Only while the orbit is the view.
    fileprivate func orbitDrag(_ translation: CGSize) {
        guard mode == .orbit else { return }
        if dragFrom == nil { dragFrom = (orbitYaw, orbitPitch) }
        guard let from = dragFrom else { return }
        orbitYaw = from.yaw - Float(translation.width) * lens.orbitTurn
        orbitPitch = openbf42ReplayOrbitClampPitch(from.pitch + Float(translation.height) * lens.orbitTilt)
        lastInteraction = CACurrentMediaTime()
    }
    fileprivate func orbitDragEnded() { dragFrom = nil }
    fileprivate func orbitPinch(_ magnification: CGFloat) {
        guard mode == .orbit, magnification > 0 else { return }
        if pinchFrom == nil { pinchFrom = orbitZoom }
        orbitZoom = openbf42ReplayOrbitClampZoom((pinchFrom ?? 1) / Float(magnification))
        lastInteraction = CACurrentMediaTime()
    }
    fileprivate func orbitPinchEnded() { pinchFrom = nil }
    fileprivate func orbitReset() {
        guard mode == .orbit else { return }
        orbitAimed = false
        orbitPitch = lens.orbitStartPitch
        orbitZoom = 1
        lastInteraction = CACurrentMediaTime()
    }

    // Between the table's SIMD values and the bridge's.
    fileprivate static func vec(_ v: SIMD3<Float>) -> OBRVec3 { OBRVec3(x: v.x, y: v.y, z: v.z) }
    fileprivate static func vec(_ v: OBRVec3) -> SIMD3<Float> { SIMD3<Float>(v.x, v.y, v.z) }
    fileprivate static func quat(_ q: simd_quatf) -> OBRQuat { OBRQuat(x: q.imag.x, y: q.imag.y, z: q.imag.z, w: q.real) }
    fileprivate static func quat(_ q: OBRQuat) -> simd_quatf { simd_quatf(ix: q.x, iy: q.y, iz: q.z, r: q.w) }

    // A model lower than 2.5 m and no wider than a man with his arms out is a soldier; a jeep is longer
    // (3.3 m and more), a tank taller.
    private static func isSoldier(_ body: Entity) -> Bool {
        let e = body.visualBounds(recursive: true, relativeTo: body).extents
        return e.y < 2.5 && max(e.x, e.z) < 2.3
    }

    // Copies the table's moving parts into the eye's world.
    private func mirror(_ table: ReplayTable, now: CFTimeInterval) {
        guard let eyeWorld else { return }
        var seen = Set<UInt32>()
        for (key, marker) in table.markers {
            guard let body = marker.children.first(where: { $0.name == "model" }) else { continue } // no dots in first person
            seen.insert(key)
            let entry: MarkerCopy
            if let known = markerCopies[key], known.source === body {
                entry = known
            } else {
                markerCopies[key]?.copy.removeFromParent()
                let copy = body.clone(recursive: true)
                ReplayMeshLighting.shared.relight(copy, sun: ReplayMeshLighting.shared.tableSun) // the eye's world is unturned (0.22.8)
                eyeWorld.addChild(copy)
                var made = MarkerCopy(source: body, copy: copy, soldier: ReplayEyes.isSoldier(body))
                ReplayEyes.pairParts(body, copy, into: &made.parts)
                if let skin = body as? ModelEntity, let copySkin = copy as? ModelEntity, !skin.jointNames.isEmpty {
                    made.skinned = (skin, copySkin)
                }
                entry = made
                markerCopies[key] = entry
            }
            entry.copy.transform = Transform(matrix: marker.transform.matrix * body.transform.matrix)
            entry.copy.isEnabled = marker.isEnabled
            guard marker.isEnabled else { continue }
            // 0.22.8: what the table's animator turned this frame (the clone was made once, in the pose of that moment).
            for part in entry.parts {
                if part.copy.isEnabled != part.source.isEnabled { part.copy.isEnabled = part.source.isEnabled }
                if part.copy.orientation != part.source.orientation { part.copy.orientation = part.source.orientation }
            }
            if let skin = entry.skinned {
                let joints = skin.source.jointTransforms
                if joints.count == skin.copy.jointTransforms.count { skin.copy.jointTransforms = joints }
            }
        }
        for (key, entry) in markerCopies where !seen.contains(key) {
            entry.copy.removeFromParent()
            markerCopies[key] = nil
        }

        // Water, flags and tracers: everything else on the table's map that is not the terrain or a building.
        let markerIDs = Set(table.markers.values.map { ObjectIdentifier($0) })
        let slow = now - slowSync > 0.5
        if slow { slowSync = now }
        var seenSimple = Set<ObjectIdentifier>()
        for child in table.world.children {
            let id = ObjectIdentifier(child)
            if child.name == "terrain" || child.name == "statics" || markerIDs.contains(id) { continue }
            seenSimple.insert(id)
            let entry: SimpleCopy
            if let known = simpleCopies[id] {
                entry = known
            } else {
                let copy = child.clone(recursive: true)
                copy.components.remove(CollisionComponent.self)
                copy.components.remove(InputTargetComponent.self)
                eyeWorld.addChild(copy)
                entry = SimpleCopy(source: child, copy: copy, kind: ReplayEyes.classify(child))
                simpleCopies[id] = entry
            }
            entry.copy.isEnabled = child.isEnabled
            guard child.isEnabled else { continue }
            var t = child.transform
            if entry.kind == .tracer { t.scale = [0.08, 0.08, 1] } // the table's tracers are 1.6 m thick to be seen
            entry.copy.transform = t
            switch entry.kind {
            case .sheet: // the Enhanced water's ripples drift every frame
                if let model = child.components[ModelComponent.self] { entry.copy.components.set(model) }
            case .flag: // 0.22.9: the game's flag waves (its joints every frame, its mesh on a capture); 0.22.8's cloth its colour
                ReplayFlagModels.mirror(child, entry.copy, slow: slow)
            default:
                break
            }
        }
        for (id, entry) in simpleCopies where !seenSimple.contains(id) {
            entry.copy.removeFromParent()
            simpleCopies[id] = nil
        }
    }

    // A model's moving parts ("part:<template>:<group>", ReplayModelAnimator) beside their copies: a clone keeps the
    // children's order, so the two trees are walked together.
    private static func pairParts(_ source: Entity, _ copy: Entity, into pairs: inout [(source: Entity, copy: Entity)]) {
        let sources = Array(source.children), copies = Array(copy.children)
        for i in 0..<min(sources.count, copies.count) {
            if sources[i].name.hasPrefix("part:") && copies[i].name == sources[i].name { pairs.append((sources[i], copies[i])) }
            pairParts(sources[i], copies[i], into: &pairs)
        }
    }

    // Trees within 40 m of the eye sway (0.22.8), in real time as the game's do.
    private func updateSway(eye: SIMD3<Float>, now: CFTimeInterval) {
        guard !swayCopies.isEmpty else { return }
        let time = ReplayLitMaterial.swayTime(now)
        for i in swayCopies {
            ReplayLitMaterial.setSway(&litCopies[i].material, time: time, centre: eye, amount: 1)
            if var model = litCopies[i].entity.components[ModelComponent.self] {
                model.materials = [litCopies[i].material]
                litCopies[i].entity.components.set(model)
            }
        }
    }

    private static func classify(_ entity: Entity) -> SimpleKind {
        if entity.children.contains(where: { $0.name == "cloth" }) { return .flag }
        let e = entity.visualBounds(recursive: true, relativeTo: entity).extents
        if e.x > 200 && e.z > 200 && e.y < 5 { return .sheet }
        if e.z > 40 && e.x < 5 && e.y < 5 { return .tracer }
        return .other
    }

    // The map's fog seen from the eye (when the Look panel's Fog is on), in metres; the sky then takes
    // the fog's colour so the distance fades into it.
    private func updateFog(_ renderer: RealityRenderer, eye: SIMD3<Float>, now: CFTimeInterval) {
        let on = ReplayModel.shared.table.fogEnabled
        let moved = simd_distance(eye, fogCentre) > 8 && now - fogClock > 0.5
        guard fogApplied != on || (on && moved) else { return }
        let changed = fogApplied != on
        fogApplied = on
        fogCentre = eye
        fogClock = now
        for i in litCopies.indices {
            ReplayLitMaterial.setFog(&litCopies[i].material, amount: on ? 1 : 0, centre: eye, metresPerUnit: 1,
                                     start: fogStart, end: fogEnd, colour: fogColour)
            if var model = litCopies[i].entity.components[ModelComponent.self] {
                model.materials = [litCopies[i].material]
                litCopies[i].entity.components.set(model)
            }
        }
        // The vehicles and soldiers too (0.22.8), with the eye's own set of their materials.
        ReplayMeshLighting.shared.setEyeFog(amount: on ? 1 : 0, centre: eye, start: fogStart, end: fogEnd, colour: fogColour)
        if changed {
            let sky: UIColor
            if on {
                // The material mixes towards the colour in linear light; the background wants it in sRGB.
                let c = fogColour
                sky = UIColor(red: CGFloat(pow(max(c.x, 0), 1 / 2.2)), green: CGFloat(pow(max(c.y, 0), 1 / 2.2)),
                              blue: CGFloat(pow(max(c.z, 0), 1 / 2.2)), alpha: 1)
            } else {
                sky = ReplayEyes.skyColour
            }
            renderer.cameraSettings.colorBackground = .color(sky.cgColor)
        }
    }

    private func render(_ renderer: RealityRenderer, now: CFTimeInterval, beforeDrawing: () -> Void = {}) {
        guard let queue = drawables else { return }
        guard frames.tryBegin(now: now) else { return }
        let drawable: TextureResource.Drawable
        do {
            drawable = try queue.nextDrawable()
        } catch {
            frames.end()
            if !loggedNoDrawable {
                loggedNoDrawable = true
                replayLog("[replay] eyes: no free drawable (\(error)), skipping frames")
            }
            return
        }
        let dt = min(max(now - lastRender, 1.0 / 90.0), 0.25)
        let inFlight = frames
        beforeDrawing() // 0.22.9: the weapon's hook, once for every frame drawn
        // The weapon's pass when the weapon shows: once the world's picture is finished, over it.
        let weapon = weaponRenderer != nil && ReplayViewModel.shared.root.isEnabled
            && ReplayViewModel.shared.root.parent === viewModelAnchor ? weaponRenderer : nil
        do {
            let output = try RealityRenderer.CameraOutput(.singleProjection(colorTexture: drawable.texture))
            try renderer.updateAndRender(deltaTime: dt, cameraOutput: output, onComplete: { _ in
                guard let weapon else {
                    drawable.present()
                    inFlight.end()
                    return
                }
                Task { @MainActor in
                    do {
                        try weapon.updateAndRender(deltaTime: dt, cameraOutput: output, onComplete: { _ in
                            drawable.present()
                            inFlight.end()
                        })
                    } catch {
                        drawable.present() // the world's picture, without the weapon
                        inFlight.end()
                    }
                }
            })
            rendered += 1
            failures = 0
            if rendered == 1 { replayLog("[replay] eyes: first frame drawn (\(formatName))") }
        } catch {
            frames.end()
            renderFailed(error)
        }
    }

    // A format the renderer cannot draw into: try the next; give up after three failures with the last.
    private func renderFailed(_ error: Error) {
        replayLog("[replay] eyes: drawing failed with \(formatName): \(error)")
        failures += 1
        if formatIndex + 1 < ReplayEyes.formats.count {
            formatIndex += 1
            failures = 0
            drawables = nil
            makeQueue()
        } else if failures >= 3 {
            gaveUp = true
            setNote(nil)
            replayLog("[replay] eyes: giving up on the first-person view")
            stop()
        }
    }

    // MARK: Pictures

    private static func plainImage(width: Int, height: Int, red: CGFloat, green: CGFloat, blue: CGFloat) -> CGImage? {
        guard let space = CGColorSpace(name: CGColorSpace.sRGB),
              let context = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0, space: space,
                                      bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return nil }
        context.setFillColor(red: red, green: green, blue: blue, alpha: 1)
        context.fill(CGRect(x: 0, y: 0, width: width, height: height))
        return context.makeImage()
    }

    // A sky-over-ground panorama (equirectangular) to light the models: blue above, earth below.
    private static func makeEnvironment() -> EnvironmentResource? {
        let width = 128, height = 64
        guard let space = CGColorSpace(name: CGColorSpace.sRGB),
              let context = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0, space: space,
                                      bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return nil }
        let zenith = SIMD3<Float>(0.50, 0.66, 0.88), horizon = SIMD3<Float>(0.84, 0.88, 0.92)
        let near = SIMD3<Float>(0.50, 0.47, 0.40), nadir = SIMD3<Float>(0.34, 0.32, 0.28)
        for row in 0..<height { // the context's rows run up from the bottom: the last is the zenith
            let up = (Float(row) + 0.5) / Float(height) * 2 - 1
            let c = up >= 0 ? horizon + (zenith - horizon) * up : near + (nadir - near) * (-up)
            context.setFillColor(red: CGFloat(c.x), green: CGFloat(c.y), blue: CGFloat(c.z), alpha: 1)
            context.fill(CGRect(x: 0, y: row, width: width, height: 1))
        }
        guard let image = context.makeImage() else { return nil }
        do {
            return try EnvironmentResource(equirectangular: image)
        } catch {
            replayLog("[replay] eyes: no sky light for the models: \(error)")
            return nil
        }
    }
}

// MARK: - The window

struct ReplayEyesView: View {
    @ObservedObject private var eyes = ReplayEyes.shared
    @Environment(\.dismissWindow) private var dismissWindow
    @Environment(\.physicalMetrics) private var metrics
    @Environment(\.displayScale) private var displayScale

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 10) {
                Image(systemName: eyes.mode == .firstPerson ? "eye.fill" : "video.fill").foregroundStyle(.secondary)
                Text(eyes.followedName ?? "Camera").font(.headline).lineLimit(1)
                if let note = eyes.note {
                    Text(note).font(.subheadline).foregroundStyle(.secondary).lineLimit(1)
                }
                Spacer(minLength: 0)
                // 0.22.9: the views, remembered.
                Picker("View", selection: $eyes.mode) {
                    ForEach(ReplayCameraMode.allCases) { Text($0.title).tag($0) }
                }
                .pickerStyle(.segmented).fixedSize()
            }
            .padding(.horizontal, 20).padding(.top, 12).padding(.bottom, 8)
            GeometryReader { proxy in
                let size = proxy.size
                RealityView { content in
                    content.add(ReplayEyes.shared.screen())
                } update: { _ in
                    ReplayEyes.shared.fitScreen(width: Float(metrics.convert(size.width, to: .meters)),
                                                height: Float(metrics.convert(size.height, to: .meters)), points: size, scale: displayScale)
                }
                // 0.22.9, the orbit: drag on the picture to turn and tilt it, pinch to zoom, double tap to go behind him again.
                .gesture(DragGesture(minimumDistance: 4).targetedToAnyEntity()
                    .onChanged { value in eyes.orbitDrag(value.translation) }
                    .onEnded { _ in eyes.orbitDragEnded() })
                .simultaneousGesture(MagnifyGesture().targetedToAnyEntity()
                    .onChanged { value in eyes.orbitPinch(value.magnification) }
                    .onEnded { _ in eyes.orbitPinchEnded() })
                .simultaneousGesture(SpatialTapGesture(count: 2).targetedToAnyEntity()
                    .onEnded { _ in eyes.orbitReset() })
                .overlay {
                    if let hint = eyes.hint {
                        Text(hint).font(.title3).multilineTextAlignment(.center)
                            .padding(.horizontal, 24).padding(.vertical, 14)
                            .glassBackgroundEffect()
                            .offset(z: 12) // in front of the picture's plane
                    }
                }
            }
        }
        .onAppear { eyes.windowAppeared(dismiss: { dismissWindow() }) }
        .onDisappear { eyes.windowDisappeared() }
    }
}

// MARK: - Opening and closing from the UIKit app

final class OpenBF42ReplayEyesScene: UIResponder, UIHostingSceneDelegate {
    static var rootScene: some SwiftUI.Scene { // RealityKit has a Scene too
        WindowGroup(id: "replay-eyes") {
            ReplayEyesView()
        }
        .defaultSize(width: 960, height: 540)
    }
}

@MainActor
enum ReplayEyesWindow {
    static var isOpen: Bool { ReplayEyes.shared.isWindowOpen }

    static func open() {
        let eyes = ReplayEyes.shared
        guard !eyes.isWindowOpen else { return }
        let now = CACurrentMediaTime()
        guard now - eyes.requestedAt > 2 else { return } // already asked for
        eyes.requestedAt = now
        guard let request = UISceneSessionActivationRequest(hostingDelegateClass: OpenBF42ReplayEyesScene.self, id: "replay-eyes") else {
            replayLog("[replay] eyes: the window could not be requested")
            eyes.windowFailed()
            return
        }
        replayLog("[replay] eyes: opening the window")
        UIApplication.shared.activateSceneSession(for: request) { error in
            replayLog("[replay] eyes: the window did not open: \(error.localizedDescription)")
            Task { @MainActor in ReplayEyes.shared.windowFailed() }
        }
    }

    // The window's own dismiss action when it has appeared; else any session the eyes scene delegate runs.
    static func close() {
        let eyes = ReplayEyes.shared
        eyes.requestedAt = 0
        if let dismiss = eyes.dismissAction {
            dismiss()
            return
        }
        for session in UIApplication.shared.openSessions where session.scene?.delegate is OpenBF42ReplayEyesScene {
            UIApplication.shared.requestSceneSessionDestruction(session, options: nil, errorHandler: nil)
        }
    }
}
