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

@MainActor
final class ReplayEyes: ObservableObject {
    static let shared = ReplayEyes()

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

    static let width = 1280, height = 720
    static let skyColour = UIColor(red: 0.62, green: 0.75, blue: 0.88, alpha: 1)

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

    // The eye, eased between frames to hide the recording's 10 Hz steps.
    private var hasEye = false
    private var eyePos = SIMD3<Float>(0, 0, 0)
    private var eyeRot = simd_quatf(angle: 0, axis: [0, 1, 0])
    private var eyePid: Int32?
    private var eyeOnFoot = true
    private var eyeFov: Float = 0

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
        guard CACurrentMediaTime() - lastFrame >= 1.0 / 30.0 - 0.004 else { return }
        // Drawn just after the room's own update has finished, not inside it.
        frameScheduled = true
        Task { @MainActor in ReplayEyes.shared.frame() }
    }

    // A new map was built or the replay was unloaded: the copy is made again when it is next needed.
    func reset() {
        stop()
        gaveUp = false
        failures = 0
        if formatIndex >= ReplayEyes.formats.count { formatIndex = 0 }
        hasEye = false
        eyePid = nil
    }

    // Lets go of the copied scene and its renderer (the window's texture stays while the window is open).
    func stop() {
        let wasRunning = renderer != nil
        if let renderer {
            renderer.entities.removeAll()
            retired.append(renderer)
            Task { @MainActor in
                try? await Task.sleep(nanoseconds: 2_000_000_000)
                let eyes = ReplayEyes.shared
                if !eyes.retired.isEmpty { eyes.retired.removeFirst() }
            }
        }
        renderer = nil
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
        screenEntity = plane
        return plane
    }

    // Fits the 16:9 picture inside the window's picture area (metres).
    fileprivate func fitScreen(width: Float, height: Float) {
        guard let screenEntity, width > 0, height > 0 else { return }
        let aspect = Float(ReplayEyes.width) / Float(ReplayEyes.height)
        var w = width, h = width / aspect
        if h > height { h = height; w = height * aspect }
        screenEntity.scale = [w, h, 1]
    }

    private func refreshLabels(_ model: ReplayModel) {
        let pid = model.following
        if pid != labelPid || (pid != nil && followedName == nil) {
            labelPid = pid
            let name = pid.flatMap { p in model.playerNames.first(where: { $0.id == p })?.name }
            if name != followedName { followedName = name }
        }
        let text: String?
        if model.phase != .playing { text = "Open a recording to see through a player's eyes" }
        else if pid == nil { text = "Follow a player on the map to see through their eyes" }
        else { text = nil }
        if text != hint { hint = text }
        if pid == nil && note != nil { note = nil }
        if gaveUp && note == nil { note = "the first-person view could not start" }
    }

    private func setNote(_ text: String?) {
        let shown = gaveUp ? "the first-person view could not start" : text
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
                let descriptor = TextureResource.DrawableQueue.Descriptor(pixelFormat: format.pixelFormat, width: ReplayEyes.width,
                                                                          height: ReplayEyes.height, usage: format.usage,
                                                                          mipmapsMode: .none, timeout: .milliseconds(4))
                let queue = try TextureResource.DrawableQueue(descriptor)
                queue.allowsNextDrawableTimeout = true
                texture.replace(withDrawables: queue)
                drawables = queue
                loggedNoDrawable = false
                replayLog("[replay] eyes: \(ReplayEyes.width)x\(ReplayEyes.height) \(format.name) drawables")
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

        let eye = PerspectiveCamera()
        eye.camera = PerspectiveCameraComponent(near: 0.1, far: 2000, fieldOfViewInDegrees: 75, fieldOfViewOrientation: .vertical)
        eyeFov = 75
        made.entities.append(world)
        made.entities.append(eye)
        made.activeCamera = eye

        renderer = made
        camera = eye
        eyeWorld = world
        sourceTerrain = terrain
        builtLightmaps = table.lightmapsEnabled
        markerCopies = [:]
        simpleCopies = [:]
        hasEye = false
        rendered = 0
        replayLog("[replay] eyes: started (\(parts) map parts, \(litCopies.count) with the game's lighting, \(swayCopies.count) swaying, \(formatName))")
        return true
    }

    private func collectLit(_ entity: Entity) {
        if let model = entity.components[ModelComponent.self], model.materials.count == 1,
           let material = model.materials.first as? ShaderGraphMaterial {
            litCopies.append(LitCopy(entity: entity, material: material))
        }
        for child in entity.children { collectLit(child) }
    }

    // One frame: follow the table, place the eye, draw.
    private func frame() {
        frameScheduled = false
        let model = ReplayModel.shared
        guard windowCount > 0, model.phase == .playing, let pid = model.following, !gaveUp else { return }
        let now = CACurrentMediaTime()
        lastFrame = now
        if renderer == nil {
            guard now - lastStartTry > 3 else { return }
            lastStartTry = now
            guard start() else { return }
        }
        guard let activeRenderer = renderer, let eye = camera else { return }
        let table = model.table

        // Where the eye is.
        let key = table.riderObject[pid]
        let marker = key.flatMap { table.markers[$0] }
        var onFoot = eyeOnFoot
        if let marker {
            let body = marker.children.first(where: { $0.name == "model" })
            let ground: SIMD3<Float>
            if let body {
                if let known = markerCopies[key ?? 0], known.source === body { onFoot = known.soldier }
                else { onFoot = ReplayEyes.isSoldier(body) }
                ground = marker.position - [0, 0.1, 0] // the table lifts a model 0.1 m over its ring
            } else {
                // The dots: a soldier is a sphere 8 m across lifted 4 m, a vehicle a block lifted 2 m.
                let e = marker.visualBounds(recursive: false, relativeTo: marker).extents
                onFoot = e.y > 7 && e.x < 9 && e.z < 9
                let lift: Float = onFoot ? 4 : 2
                ground = marker.position - SIMD3<Float>(0, lift, 0)
            }
            let q = marker.orientation
            let targetPos: SIMD3<Float>
            let targetRot: simd_quatf
            if onFoot {
                // Level, turned only: the recording keeps the soldier's heading, not where he looks up or down.
                var forward = q.act([0, 0, -1])
                forward.y = 0
                let yaw = simd_length(forward) > 1e-4 ? atan2(-forward.x, -forward.z) : 0
                targetRot = simd_quatf(angle: yaw, axis: [0, 1, 0])
                targetPos = ground + [0, 1.65, 0]
            } else {
                targetRot = q
                targetPos = marker.position + q.act([0, 2.2, 0])
            }
            if !hasEye || pid != eyePid || onFoot != eyeOnFoot || simd_distance(targetPos, eyePos) > 30 {
                eyePos = targetPos
                eyeRot = targetRot
            } else {
                eyePos += (targetPos - eyePos) * 0.5
                eyeRot = simd_slerp(eyeRot, targetRot, 0.5)
            }
            let settled = simd_distance(targetPos, eyePos) < 0.002 && abs(simd_dot(targetRot.vector, eyeRot.vector)) > 0.99999
            hasEye = true
            eyePid = pid
            eyeOnFoot = onFoot
            setNote(nil)
            // Paused and still: twice a second is enough (the Look switches still show), unless trees sway in view
            // (0.22.9: they sway in real time, as in the game, so they keep the full rate).
            let still = swayCopies.isEmpty ? 0.5 : 1.0 / 30.0
            if settled && model.time == lastFrameTime && pid == lastFramePid && now - lastRender < still { return }
        } else {
            setNote("not on the battlefield right now")
            guard hasEye, eyePid == pid else { return } // nothing of theirs to show yet
            if model.time == lastFrameTime && pid == lastFramePid && now - lastRender < 0.5 { return }
        }

        mirror(table, now: now)
        if let key, let copy = markerCopies[key]?.copy {
            copy.isEnabled = copy.isEnabled && !onFoot // on foot the eye is inside their head
        }

        eye.transform = Transform(scale: [1, 1, 1], rotation: eyeRot, translation: eyePos)
        let fov: Float = eyeOnFoot ? 75 : 70
        if fov != eyeFov {
            eyeFov = fov
            eye.camera = PerspectiveCameraComponent(near: 0.1, far: 2000, fieldOfViewInDegrees: fov, fieldOfViewOrientation: .vertical)
        }
        updateSway(eye: eyePos, now: now)
        updateFog(activeRenderer, eye: eyePos, now: now)
        render(activeRenderer, now: now)
        lastFrameTime = model.time
        lastFramePid = pid
        lastRender = now
    }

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
            case .flag: // the cloth takes its owner's colour
                if slow, let cloth = child.children.first, let model = cloth.components[ModelComponent.self],
                   let copyCloth = entry.copy.children.first {
                    copyCloth.components.set(model)
                }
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

    private func render(_ renderer: RealityRenderer, now: CFTimeInterval) {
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
        do {
            let output = try RealityRenderer.CameraOutput(.singleProjection(colorTexture: drawable.texture))
            try renderer.updateAndRender(deltaTime: dt, cameraOutput: output, onComplete: { _ in
                drawable.present()
                inFlight.end()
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

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 10) {
                Image(systemName: "eye.fill").foregroundStyle(.secondary)
                Text(eyes.followedName ?? "First person").font(.headline).lineLimit(1)
                if let note = eyes.note {
                    Text(note).font(.subheadline).foregroundStyle(.secondary).lineLimit(1)
                }
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 20).padding(.top, 12).padding(.bottom, 8)
            GeometryReader { proxy in
                let size = proxy.size
                RealityView { content in
                    content.add(ReplayEyes.shared.screen())
                } update: { _ in
                    ReplayEyes.shared.fitScreen(width: Float(metrics.convert(size.width, to: .meters)),
                                                height: Float(metrics.convert(size.height, to: .meters)))
                }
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
