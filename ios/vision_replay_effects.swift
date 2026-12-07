// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.7, 0.22.8): the game's own effects (the mod's own in a mod's round) as RealityKit particle
// emitters, and its projectiles in flight, at true scale. The bridge (replay_effects.mm) reads the effects,
// weapons and projectiles from the game files on the headset and flies every recorded shot up front; here its
// emitters become ParticleEmitterComponents and its flights move meshes over the map.
// Design: docs/superpowers/specs/2026-12-07-replay-table-0227-design.md ("The game's effects and projectiles").
// 0.22.8: sprite textures arrive made ready for their blend (premultiplied, or opaque with the alpha in the colour:
// the game's white, alpha-shaped sprites drew as squares), a one-shot's first particle comes at once as the game's
// does, tiny particles are cut by what they measure at the current zoom, muzzle flashes are skipped only when the
// replay runs fast, and live effects keep their size and heading on the map when it turns or zooms.
import Foundation
import QuartzCore
import RealityKit
import UIKit

@MainActor
final class ReplayEffectsPlayer {
    private var effects: OpaquePointer?
    // The Look tab's Effects switch: off clears everything shown.
    var enabled = true { didSet { if !enabled { clear() } } }

    static let maxLive = 150             // emitters alive at once
    static let maxStartsPerFrame = 48
    // Particles never bigger than this on the table (m) at the zoom they start at are not worth an emitter: about a
    // pixel and a half at arm's length (0.22.8; 1.5 mm cut most of the game's sparks and flashes at the table's size).
    static let smallest: Float = 0.0005
    static let longestLoop: Double = 8   // a looping effect its bundle does not end plays this long
    static let fastRate: Double = 4.5    // replay seconds a real second above which muzzle flashes are left out
    static let mostParticles: Float = 1500 // one emitter's live particles at most

    private struct Template { let e: OBREmitter; let image: TextureResource? }
    private var templates: [[Template]] = []      // per effect
    private var kinds: [OBRProjectileType] = []   // per projectile type
    private var kindTrails: [[OBRAttachedEffect]] = []
    private var prototypes: [Entity?] = []

    // Where an effect plays: BF world position and the game's right, up and forward axes there.
    private struct Frame {
        var position: SIMD3<Float>, right: SIMD3<Float>, up: SIMD3<Float>, forward: SIMD3<Float>
        var damage: Float = 0
        func at(_ local: SIMD3<Float>) -> SIMD3<Float> { position + right * local.x + up * local.y + forward * local.z }
    }
    @MainActor private final class Live {
        let entity: Entity
        var component: ParticleEmitterComponent
        var emitLeft: Double            // real seconds it still emits (.infinity: until stopped)
        var tail: Double                // real seconds its last particles live after it stops
        var anchor: SIMD3<Float>        // its place in the map's own metres (kept there when the map moves)
        var local = SIMD3<Float>(0, 0, 0) // a riding emitter's place on its carrier (BF metres, the carrier's axes)
        var view = matrix_identity_float4x4 // the map's place in the root when it started (0.22.8): it turns and grows with it
        var rate: Float = 0             // its birth rate as made, and the carrier speed that rate is for (0: any; 0.22.8)
        var atSpeed: Float = 0
        var life: Float = 0             // its particles' longest life (s), for the cap on how many live at once
        let priority: Int32
        let looping: Bool
        var emitting = true
        var gone = false
        init(entity: Entity, component: ParticleEmitterComponent, emitLeft: Double, tail: Double, anchor: SIMD3<Float>, priority: Int32, looping: Bool) {
            self.entity = entity; self.component = component; self.emitLeft = emitLeft; self.tail = tail
            self.anchor = anchor; self.priority = priority; self.looping = looping
        }
    }
    private var live: [Live] = []
    private var pool: [Entity] = []
    private var slots: [UInt32: [Live]] = [:]              // a weapon's muzzle effect: the next one stops it
    private struct Pending { let due: Double; let effect: Int; let emitter: Int; let frame: Frame; let priority: Int32 }
    private var pending: [Pending] = []                    // emitters waiting out their delay (replay time)
    private var projectiles: [UInt32: (entity: Entity, kind: Int)] = [:]
    private var projectilePool: [Int: [Entity]] = [:]
    private var trails: [UInt32: [Live]] = [:]             // a projectile's own effects, riding on it
    private struct Armor { var stage: Int32 = .min; var known = false; var frozen = false; var emitters: [Live] = [] }
    private var armor: [UInt32: Armor] = [:]               // vehicles' damage effects, by object
    // Vehicles' spring effects (0.22.8): per object, its speed over the replay and each spring's emitters.
    private struct Wheels { var at = SIMD3<Float>(0, 0, 0); var t: Double = -1; var speed: Float = 0; var emitters: [Int: [Live]] = [:] }
    private var wheels: [UInt32: Wheels] = [:]
    static let maxWheelEmitters = 40
    private var lastClock: CFTimeInterval = 0
    private var lastTime: Double = -1
    private var eventBuffer = [OBREffectEvent](repeating: OBREffectEvent(), count: 256)
    private var projectileBuffer = [OBRProjectile](repeating: OBRProjectile(), count: 512)
    private var markerBuffer = [OBRMarker](repeating: OBRMarker(), count: 1024)
    private var attachedBuffer = [OBRAttachedEffect](repeating: OBRAttachedEffect(), count: 32)

    // Makes the sprites' textures, the emitter templates and the projectiles' meshes once. The player keeps
    // using `effects`: free it with close() (not openbf42ReplayFreeEffects) when the round is unloaded.
    init(effects: OpaquePointer) async {
        self.effects = effects
        let textureCount = Int(openbf42ReplayEffectTextureCount(effects))
        var images = [TextureResource?](repeating: nil, count: textureCount)
        for i in 0..<textureCount {
            var width: UInt32 = 0, height: UInt32 = 0
            if let pixels = openbf42ReplayEffectTexture(effects, Int32(i), &width, &height), width > 0, height > 0 {
                images[i] = try? await ReplayEffectsPlayer.spriteTexture(pixels, width: Int(width), height: Int(height),
                                                                         premultiplied: openbf42ReplayEffectTexturePremultiplied(effects, Int32(i)) != 0)
            }
        }
        let missing = images.filter { $0 == nil }.count
        if missing > 0 { replayLog("[replay] effects: \(missing) of \(textureCount) sprite textures could not be made") }
        var all: [[Template]] = []
        var emitterCount = 0
        for e in 0..<Int(openbf42ReplayEffectCount(effects)) {
            var list: [Template] = []
            for k in 0..<Int(openbf42ReplayEffectEmitterCount(effects, Int32(e))) {
                var emitter = OBREmitter()
                openbf42ReplayEffectEmitter(effects, Int32(e), Int32(k), &emitter)
                let image = emitter.texture >= 0 && Int(emitter.texture) < images.count ? images[Int(emitter.texture)] : nil
                list.append(Template(e: emitter, image: image))
            }
            emitterCount += list.count
            all.append(list)
        }
        templates = all
        var types: [OBRProjectileType] = [], typeTrails: [[OBRAttachedEffect]] = []
        var trailBuffer = [OBRAttachedEffect](repeating: OBRAttachedEffect(), count: 32)
        for t in 0..<Int(openbf42ReplayProjectileTypeCount(effects)) {
            var info = OBRProjectileType()
            openbf42ReplayProjectileTypeInfo(effects, Int32(t), &info)
            types.append(info)
            let n = Int(trailBuffer.withUnsafeMutableBufferPointer { openbf42ReplayProjectileTypeEffects(effects, Int32(t), $0.baseAddress, Int32($0.count)) })
            typeTrails.append(Array(trailBuffer.prefix(n)))
        }
        kinds = types
        kindTrails = typeTrails
        prototypes = await ReplayEffectsPlayer.projectilePrototypes(effects, types)
        replayLog("[replay] effects on the table: \(all.count) effects, \(emitterCount) emitters, \(textureCount) sprite textures, "
                  + "\(prototypes.compactMap { $0 }.count) projectile meshes")
    }

    // Done with the round: everything shown goes, and the bridge's effects are freed.
    func close() {
        clear()
        if let effects { openbf42ReplayFreeEffects(effects) }
        effects = nil
    }

    func clear() {
        for l in live { recycle(l) }
        live = []; pending = []; slots = [:]; trails = [:]; armor = [:]; wheels = [:]
        for (_, p) in projectiles { p.entity.removeFromParent() }
        projectiles = [:]; projectilePool = [:]
        lastTime = -1
    }

    // When the map turns, grows or moves: every live effect back on its spot of the map, turned and grown with it
    // since it started (0.22.8: an effect started at the table's size no longer stays tiny when you zoom in).
    func relayout(root: Entity, world: Entity) {
        let view = world.transformMatrix(relativeTo: root)
        for l in live where !l.gone {
            let delta = view * l.view.inverse
            let x = SIMD3<Float>(delta.columns.0.x, delta.columns.0.y, delta.columns.0.z)
            let y = SIMD3<Float>(delta.columns.1.x, delta.columns.1.y, delta.columns.1.z)
            let z = SIMD3<Float>(delta.columns.2.x, delta.columns.2.y, delta.columns.2.z)
            let scale = simd_length(x)
            if scale > 1e-6, scale.isFinite {
                l.entity.orientation = simd_quatf(simd_float3x3(columns: (x / scale, y / scale, z / scale)))
                l.entity.scale = SIMD3(repeating: scale)
            }
            l.entity.position = world.convert(position: l.anchor, to: root)
        }
    }

    // A sprite's texture as the bridge made it ready (0.22.8): premultiplied by its alpha, or opaque with the alpha
    // worked into its colour, and said so to CoreGraphics so RealityKit takes it as it is.
    private static func spriteTexture(_ pixels: UnsafePointer<UInt8>, width: Int, height: Int, premultiplied: Bool) async throws -> TextureResource {
        let data = Data(bytes: pixels, count: width * height * 4)
        let info = premultiplied ? CGImageAlphaInfo.premultipliedLast : CGImageAlphaInfo.noneSkipLast
        guard let space = CGColorSpace(name: CGColorSpace.sRGB), let provider = CGDataProvider(data: data as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                                  space: space, bitmapInfo: CGBitmapInfo(rawValue: info.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else {
            throw NSError(domain: "Replay", code: 2, userInfo: [NSLocalizedDescriptionKey: "A sprite texture could not be made"])
        }
        return try await TextureResource(image: image, options: .init(semantic: .color, mipmapsMode: .allocateAndGenerateAll))
    }

    // Each frame. Effects starting in [t0, t1) only while playing forward by less than 2 s (no burst after a
    // seek); projectiles moved to t1; vehicles' damage effects kept on them.
    func update(replay: OpaquePointer, t0: Double, t1: Double, playing: Bool, root: Entity, world: Entity, metres: Float,
                place: (SIMD3<Float>) -> SIMD3<Float>) {
        let clock = CACurrentMediaTime()
        let dt = lastClock > 0 ? min(clock - lastClock, 0.25) : 0
        lastClock = clock
        guard enabled, let effects else { return }
        age(dt) // RealityKit runs the particles in real time
        let forward = playing && t1 > t0 && t1 - t0 < 2
        // How fast the replay runs, in replay seconds a real second (0.22.8): a slow frame at normal speed keeps its
        // muzzle flashes.
        let rate = dt > 0 ? (t1 - t0) / max(dt, 1.0 / 120) : 1
        if !forward {
            pending.removeAll()
            if t1 != lastTime && lastTime >= 0 { resetArmor() } // a seek: damage effects are chosen again
        }
        lastTime = t1
        var budget = ReplayEffectsPlayer.maxStartsPerFrame
        if forward {
            // Emitters whose delay has run out.
            if !pending.isEmpty {
                var later: [Pending] = []
                for p in pending {
                    if p.due >= t1 { later.append(p); continue }
                    guard budget > 0, p.effect < templates.count, p.emitter < templates[p.effect].count else { continue }
                    budget -= 1
                    _ = spawn(templates[p.effect][p.emitter], frame: p.frame, riding: false, priority: p.priority,
                              root: root, world: world, metres: metres, place: place)
                }
                pending = later
            }
            // The effects that start now.
            let n = Int(eventBuffer.withUnsafeMutableBufferPointer { openbf42ReplayEffectEvents(effects, t0, t1, $0.baseAddress, Int32($0.count)) })
            let fast = rate > ReplayEffectsPlayer.fastRate // running fast: no muzzle flashes, the rest keeps up
            for i in 0..<n where budget > 0 {
                let event = eventBuffer[i]
                if fast && event.priority == 0 { continue }
                let effect = Int(event.effect)
                guard effect >= 0, effect < templates.count, !templates[effect].isEmpty else { continue }
                budget -= 1
                let frame = Frame(position: [event.x, event.y, event.z], right: [event.rx, event.ry, event.rz],
                                  up: [event.ux, event.uy, event.uz], forward: [event.fx, event.fy, event.fz])
                if event.owner != 0, let previous = slots[event.owner] { for l in previous where l.looping { stop(l) } }
                var started: [Live] = []
                for (k, template) in templates[effect].enumerated() {
                    if template.e.probability < 1 && Float.random(in: 0..<1) >= template.e.probability { continue }
                    if template.e.delay > 0.02 {
                        pending.append(Pending(due: event.t + Double(template.e.delay), effect: effect, emitter: k, frame: frame, priority: event.priority))
                        continue
                    }
                    if let l = spawn(template, frame: frame, riding: false, priority: event.priority, root: root, world: world, metres: metres, place: place) {
                        started.append(l)
                    }
                }
                if event.owner != 0 { slots[event.owner] = started }
            }
            if slots.count > 512 { slots = slots.filter { entry in entry.value.contains { !$0.gone } } }
        }
        moveProjectiles(effects, t: t1, forward: forward, root: root, world: world, metres: metres, place: place)
        let count = Int(markerBuffer.withUnsafeMutableBufferPointer { openbf42ReplayMarkers(replay, t1, $0.baseAddress, Int32($0.count)) })
        keepArmor(effects, markers: count, forward: forward, root: root, world: world, metres: metres, place: place)
        keepWheels(effects, markers: count, t: t1, forward: forward, root: root, world: world, metres: metres, place: place)
    }

    // MARK: Emitters

    private func spawn(_ template: Template, frame: Frame, riding: Bool, priority: Int32, root: Entity, world: Entity, metres: Float,
                       place: (SIMD3<Float>) -> SIMD3<Float>) -> Live? {
        let e = template.e
        guard metres > 0, (e.size + e.sizeVariation) * max(1, e.sizeEnd) * metres >= ReplayEffectsPlayer.smallest else { return nil }
        if live.count >= ReplayEffectsPlayer.maxLive && !makeRoom(for: priority) { return nil }
        let origin = frame.at([e.x, e.y, e.z])
        let at = place(origin)
        var c = ParticleEmitterComponent()
        // The birth box: its half-extents along the effect's axes, as a box along the root's.
        var half = SIMD3<Float>(repeating: 0)
        for (axis, extent) in [(frame.right, e.boxX), (frame.up, e.boxY), (frame.forward, e.boxZ)] where extent > 0 {
            half += simd_abs(rootDirection(axis, from: origin, at: at, root: root, world: world, place: place)) * extent
        }
        c.emitterShape = half == SIMD3<Float>(repeating: 0) ? .point : .box
        c.birthLocation = .volume
        c.emitterShapeSize = half * 2 * metres
        c.birthDirection = .local
        c.emissionDirection = rootDirection(frame.right * e.dx + frame.up * e.dy + frame.forward * e.dz, from: origin, at: at,
                                            root: root, world: world, place: place)
        c.speed = e.speed * metres
        c.speedVariation = e.speedVariation * metres
        c.particlesInheritTransform = !riding // a riding emitter leaves its particles behind as it moves
        typealias EmitTime = ParticleEmitterComponent.Timing.VariableDuration
        let emit = EmitTime(duration: Double(e.emitDuration))
        if e.looping != 0 {
            let idle: EmitTime? = e.idle > 0 ? EmitTime(duration: Double(e.idle)) : nil
            c.timing = .repeating(warmUp: nil, emit: emit, idle: idle)
        } else {
            c.timing = .once(warmUp: nil, emit: emit)
        }
        c.mainEmitter.birthRate = e.birthRate
        if e.looping == 0 {
            // The game's first particle comes the moment it starts (ParticleScene's schedule): a burst of one, the
            // rest over the cycle (0.22.8; a short cycle's rate alone could round to nothing).
            let count = Int((e.birthRate * e.emitDuration).rounded())
            if count >= 1 {
                c.burstCount = 1
                c.mainEmitter.birthRate = Float(count - 1) / max(e.emitDuration, 1.0 / 60)
                c.burst()
            }
        }
        // Each live particle costs the headset a quad: one emitter keeps at most 1500 at once (0.22.8; the game's own
        // stay far under it, a mod's may not).
        let alive = c.mainEmitter.birthRate * (e.lifeSpan + e.lifeSpanVariation)
        if alive > ReplayEffectsPlayer.mostParticles { c.mainEmitter.birthRate *= ReplayEffectsPlayer.mostParticles / alive }
        c.mainEmitter.spreadingAngle = e.spreadingAngle
        c.mainEmitter.lifeSpan = Double(e.lifeSpan)
        c.mainEmitter.lifeSpanVariation = Double(e.lifeSpanVariation)
        c.mainEmitter.size = e.size * metres
        c.mainEmitter.sizeVariation = e.sizeVariation * metres
        c.mainEmitter.sizeMultiplierAtEndOfLifespan = e.sizeEnd
        c.mainEmitter.sizeMultiplierAtEndOfLifespanPower = e.sizePower
        c.mainEmitter.acceleration = [0, e.accelerationY * metres, 0]
        c.mainEmitter.dampingFactor = e.damping
        c.mainEmitter.angle = e.angle
        c.mainEmitter.angleVariation = e.angleVariation
        c.mainEmitter.angularSpeed = e.angularSpeed
        c.mainEmitter.angularSpeedVariation = e.angularSpeedVariation
        var start = SIMD3<Float>(e.startR, e.startG, e.startB), end = SIMD3<Float>(e.endR, e.endG, e.endB)
        if e.damageColour != 0 { // hasStaticColor: the colour by how damaged its vehicle is
            start += (SIMD3<Float>(e.damagedR, e.damagedG, e.damagedB) - start) * min(max(frame.damage, 0), 1)
            end = start
        }
        c.mainEmitter.color = .evolving(start: ReplayEffectsPlayer.colour(start, e.alpha, e.colourVariation),
                                        end: ReplayEffectsPlayer.colour(end, e.alpha, e.colourVariation))
        c.mainEmitter.opacityCurve = ReplayEffectsPlayer.opacity(e.opacity)
        c.mainEmitter.blendMode = e.additive != 0 ? .additive : .alpha
        c.mainEmitter.isLightingEnabled = false
        c.mainEmitter.billboardMode = .billboard
        if let image = template.image { c.mainEmitter.image = image }
        if e.gridSide > 1 {
            var frames = ParticleEmitterComponent.ParticleEmitter.ImageSequence()
            frames.rowCount = Int(e.gridSide)
            frames.columnCount = Int(e.gridSide)
            frames.frameRate = e.frameRate
            frames.frameRateVariation = e.frameRateVariation
            frames.initialFrame = Int(e.initialFrame)
            frames.initialFrameVariation = Int(e.initialFrameVariation)
            frames.animationMode = .looping
            c.mainEmitter.imageSequence = frames
        }
        let entity = pool.popLast() ?? Entity()
        entity.position = world.convert(position: at, to: root)
        entity.orientation = simd_quatf(ix: 0, iy: 0, iz: 0, r: 1)
        entity.scale = SIMD3(repeating: 1)
        entity.components.set(c)
        root.addChild(entity)
        // How long it emits: a one-shot its cycle; a looping one its bundle's life, or for as long as it rides.
        let emitting: Double
        if e.looping == 0 { emitting = Double(e.emitDuration) + 0.05 }
        else if e.stopAfter > 0 { emitting = Double(e.stopAfter) }
        else { emitting = riding ? .infinity : ReplayEffectsPlayer.longestLoop }
        let l = Live(entity: entity, component: c, emitLeft: emitting, tail: Double(e.lifeSpan + e.lifeSpanVariation) + 0.25,
                     anchor: at, priority: priority, looping: e.looping != 0)
        l.local = SIMD3<Float>(e.x, e.y, e.z)
        l.view = world.transformMatrix(relativeTo: root)
        l.rate = c.mainEmitter.birthRate
        l.atSpeed = e.intensityAtSpeed
        l.life = e.lifeSpan + e.lifeSpanVariation
        live.append(l)
        return l
    }

    // A BF direction at `origin` as a unit direction in the root's axes.
    private func rootDirection(_ v: SIMD3<Float>, from origin: SIMD3<Float>, at: SIMD3<Float>, root: Entity, world: Entity,
                               place: (SIMD3<Float>) -> SIMD3<Float>) -> SIMD3<Float> {
        let d = world.convert(direction: place(origin + v) - at, to: root)
        let length = simd_length(d)
        return length > 1e-9 ? d / length : SIMD3<Float>(0, 1, 0)
    }

    // Too many at once: the oldest of the least important (no more important than the newcomer) gives way.
    private func makeRoom(for priority: Int32) -> Bool {
        var chosen: Int?
        for (i, l) in live.enumerated() where !l.gone && l.priority <= priority {
            if let c = chosen, live[c].priority <= l.priority { continue }
            chosen = i
        }
        guard let index = chosen else { return false }
        recycle(live[index])
        live.remove(at: index)
        return true
    }

    // Stops emitting; its particles finish their lives. A one-shot emitter is left alone (it stops by itself).
    private func stop(_ l: Live) {
        guard !l.gone, l.emitting else { return }
        l.emitting = false
        if l.looping {
            l.component.isEmitting = false
            l.entity.components.set(l.component)
        }
    }

    private func recycle(_ l: Live) {
        guard !l.gone else { return }
        l.gone = true
        l.entity.components.remove(ParticleEmitterComponent.self)
        l.entity.removeFromParent()
        if pool.count < 64 { pool.append(l.entity) }
    }

    private func age(_ dt: Double) {
        guard dt > 0, !live.isEmpty else { return }
        var kept: [Live] = []
        kept.reserveCapacity(live.count)
        for l in live where !l.gone {
            if l.emitting {
                l.emitLeft -= dt
                if l.emitLeft <= 0 { stop(l) }
            } else {
                l.tail -= dt
                if l.tail <= 0 { recycle(l); continue }
            }
            kept.append(l)
        }
        live = kept
    }

    private static func colour(_ c: SIMD3<Float>, _ alpha: Float, _ variation: Float) -> ParticleEmitterComponent.ParticleEmitter.ParticleColor.ColorValue {
        func ui(_ v: SIMD3<Float>) -> UIColor {
            UIColor(red: CGFloat(min(max(v.x, 0), 1)), green: CGFloat(min(max(v.y, 0), 1)), blue: CGFloat(min(max(v.z, 0), 1)),
                    alpha: CGFloat(min(max(alpha, 0), 1)))
        }
        if variation > 0.004 { return .random(a: ui(c - SIMD3(repeating: variation)), b: ui(c + SIMD3(repeating: variation))) }
        return .single(ui(c))
    }

    private static func opacity(_ shape: Int32) -> ParticleEmitterComponent.ParticleEmitter.OpacityCurve {
        switch shape {
        case 1: return .linearFadeOut
        case 2: return .linearFadeIn
        case 3: return .gradualFadeInOut
        case 4: return .quickFadeInOut
        case 5: return .easeFadeIn
        case 6: return .easeFadeOut
        default: return .constant
        }
    }

    // MARK: Projectiles

    // The game's right, up and forward for a heading (right = up × forward: its axes are left-handed).
    private static func axes(_ heading: SIMD3<Float>) -> (SIMD3<Float>, SIMD3<Float>, SIMD3<Float>) {
        let length = simd_length(heading)
        let f = length > 1e-6 ? heading / length : SIMD3<Float>(0, 0, 1)
        let up: SIMD3<Float> = abs(f.y) > 0.999 ? [0, 0, 1] : [0, 1, 0]
        let r = simd_normalize(simd_cross(up, f))
        return (r, simd_normalize(simd_cross(f, r)), f)
    }

    private func moveProjectiles(_ effects: OpaquePointer, t: Double, forward: Bool, root: Entity, world: Entity, metres: Float,
                                 place: (SIMD3<Float>) -> SIMD3<Float>) {
        let n = Int(projectileBuffer.withUnsafeMutableBufferPointer { openbf42ReplayProjectilesAt(effects, t, $0.baseAddress, Int32($0.count)) })
        var seen = Set<UInt32>()
        for i in 0..<n {
            let p = projectileBuffer[i]
            let kind = Int(p.type)
            guard kind >= 0, kind < kinds.count else { continue }
            seen.insert(p.id)
            let bf = SIMD3<Float>(p.x, p.y, p.z)
            let (r, u, f) = ReplayEffectsPlayer.axes([p.fx, p.fy, p.fz])
            let local = place(bf)
            if kinds[kind].drawn != 0, kind < prototypes.count, let prototype = prototypes[kind] {
                let entity: Entity
                if let shown = projectiles[p.id] { entity = shown.entity } else {
                    entity = projectilePool[kind]?.popLast() ?? prototype.clone(recursive: true)
                    world.addChild(entity)
                    projectiles[p.id] = (entity, kind)
                }
                entity.position = local
                // The mesh is in the table's handedness (z mirrored): its axes are the game's, mirrored, forward reversed.
                let mr = place(bf + r) - local, mu = place(bf + u) - local, mf = place(bf + f) - local
                entity.orientation = simd_quatf(simd_float3x3(columns: (mr, mu, -mf)))
                entity.scale = kinds[kind].tracer != 0 ? [10, 10, max(p.length, 0.001)] : [1, 1, 1] // the game's tracer stretch
            }
            // Its own effects ride on it (a rocket's smoke), started with it while playing forward.
            if trails[p.id] == nil && forward && kind < kindTrails.count && !kindTrails[kind].isEmpty {
                let frame = Frame(position: bf, right: r, up: u, forward: f)
                var riding: [Live] = []
                for a in kindTrails[kind] where a.effect >= 0 && Int(a.effect) < templates.count {
                    let offset = SIMD3<Float>(a.x, a.y, a.z)
                    var at = frame
                    at.position = frame.at(offset)
                    for template in templates[Int(a.effect)] {
                        if template.e.probability < 1 && Float.random(in: 0..<1) >= template.e.probability { continue }
                        if let l = spawn(template, frame: at, riding: true, priority: 2, root: root, world: world, metres: metres, place: place) {
                            l.local = offset + SIMD3<Float>(template.e.x, template.e.y, template.e.z)
                            riding.append(l)
                        }
                    }
                }
                trails[p.id] = riding
            }
            if let riding = trails[p.id] {
                for l in riding where !l.gone {
                    l.anchor = place(bf + r * l.local.x + u * l.local.y + f * l.local.z)
                    l.entity.position = world.convert(position: l.anchor, to: root)
                }
            }
        }
        for (id, shown) in projectiles where !seen.contains(id) {
            shown.entity.removeFromParent()
            if (projectilePool[shown.kind]?.count ?? 0) < 32 { projectilePool[shown.kind, default: []].append(shown.entity) }
            projectiles[id] = nil
        }
        for (id, riding) in trails where !seen.contains(id) {
            for l in riding { stop(l) }
            trails[id] = nil
        }
    }

    // One prototype per projectile type that is drawn: its own mesh, or a stand-in (a dark round for a shell,
    // a thin streak for a tracer, stretched 10, 10, length like the game's).
    private static func projectilePrototypes(_ effects: OpaquePointer, _ types: [OBRProjectileType]) async -> [Entity?] {
        let textureCount = Int(openbf42ReplayProjectileTextureCount(effects))
        var textures = [TextureResource?](repeating: nil, count: textureCount)
        var masks = [TextureResource?](repeating: nil, count: textureCount)
        for i in 0..<textureCount {
            var width: UInt32 = 0, height: UInt32 = 0
            if let pixels = openbf42ReplayProjectileTexture(effects, Int32(i), &width, &height), width > 0, height > 0 {
                textures[i] = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: false)
            }
            if let mask = openbf42ReplayProjectileTextureMask(effects, Int32(i), &width, &height), width > 0, height > 0 {
                masks[i] = try? await ReplayTable.texture(mask, width: Int(width), height: Int(height), alpha: false)
            }
        }
        var out: [Entity?] = []
        for (t, info) in types.enumerated() {
            guard info.drawn != 0 else { out.append(nil); continue }
            var descriptors = [MeshDescriptor]()
            var materials = [any RealityKit.Material]()
            for b in 0..<Int(openbf42ReplayProjectileBatchCount(effects, Int32(t))) {
                var batch = OBRBatchInfo()
                openbf42ReplayProjectileBatchInfo(effects, Int32(t), Int32(b), &batch)
                let n = Int(batch.vertexCount), indexCount = Int(batch.indexCount)
                guard n > 0, indexCount >= 3,
                      let p = openbf42ReplayProjectileBatchPositions(effects, Int32(t), Int32(b)),
                      let nm = openbf42ReplayProjectileBatchNormals(effects, Int32(t), Int32(b)),
                      let uv = openbf42ReplayProjectileBatchUVs(effects, Int32(t), Int32(b)),
                      let idx = openbf42ReplayProjectileBatchIndices(effects, Int32(t), Int32(b)) else { continue }
                var positions = [SIMD3<Float>](), normals = [SIMD3<Float>](), uvs = [SIMD2<Float>]()
                positions.reserveCapacity(n); normals.reserveCapacity(n); uvs.reserveCapacity(n)
                for v in 0..<n {
                    positions.append(SIMD3<Float>(p[3 * v], p[3 * v + 1], p[3 * v + 2]))
                    normals.append(SIMD3<Float>(nm[3 * v], nm[3 * v + 1], nm[3 * v + 2]))
                    uvs.append(SIMD2<Float>(uv[2 * v], 1 - uv[2 * v + 1])) // the game's v runs down the image, RealityKit's up
                }
                var descriptor = MeshDescriptor(name: "projectile \(t) part \(b)")
                descriptor.positions = MeshBuffers.Positions(positions)
                descriptor.normals = MeshBuffers.Normals(normals)
                descriptor.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
                descriptor.primitives = .triangles(Array(UnsafeBufferPointer(start: idx, count: indexCount)))
                descriptor.materials = .allFaces(UInt32(materials.count))
                descriptors.append(descriptor)
                let index = Int(batch.texture)
                let texture = index >= 0 && index < textures.count ? textures[index] : nil
                if info.tracer != 0 { // a tracer glows: unlit
                    var material = UnlitMaterial(color: UIColor(red: 1, green: 0.9, blue: 0.6, alpha: 1))
                    if let texture { material.color = .init(tint: .white, texture: .init(texture)) }
                    if let mask = index >= 0 && index < masks.count ? masks[index] : nil {
                        material.blending = .transparent(opacity: .init(texture: .init(mask)))
                    }
                    materials.append(material)
                } else {
                    var material = PhysicallyBasedMaterial()
                    if let texture {
                        material.baseColor = .init(tint: .white, texture: ReplayTable.repeating(texture))
                        let cuts = batch.alphaTest != 0 && batch.alphaRef > 0
                        if let mask = index >= 0 && index < masks.count ? masks[index] : nil, cuts || batch.transparent != 0 {
                            material.blending = .transparent(opacity: .init(texture: ReplayTable.repeating(mask)))
                            if cuts { material.opacityThreshold = batch.alphaRef }
                        }
                    } else {
                        material.baseColor = .init(tint: UIColor(white: 0.35, alpha: 1))
                    }
                    material.roughness = 0.8
                    material.metallic = 0.2
                    if batch.twoSided != 0 { material.faceCulling = .none }
                    materials.append(material)
                }
            }
            if !descriptors.isEmpty, let mesh = try? await MeshResource(from: descriptors) {
                out.append(ModelEntity(mesh: mesh, materials: materials))
            } else if info.tracer != 0 {
                out.append(ModelEntity(mesh: .generateBox(width: 0.01, height: 0.01, depth: 0.05),
                                       materials: [UnlitMaterial(color: UIColor(red: 1, green: 0.85, blue: 0.4, alpha: 1))]))
            } else {
                out.append(ModelEntity(mesh: .generateSphere(radius: min(max(info.radius, 0.08), 1)),
                                       materials: [UnlitMaterial(color: UIColor(white: 0.2, alpha: 1))]))
            }
        }
        return out
    }

    // MARK: Vehicles' damage effects

    private func resetArmor() {
        for (_, state) in armor { for l in state.emitters { stop(l) } }
        armor = [:]
    }

    // As viewer.mm's Armor effects: the stage restarts its effects only when it changes, they ride on the vehicle's
    // root, and the stage is frozen once it is destroyed. After a seek only the looping ones start (no replayed blasts).
    private func keepArmor(_ effects: OpaquePointer, markers count: Int, forward: Bool, root: Entity, world: Entity, metres: Float,
                           place: (SIMD3<Float>) -> SIMD3<Float>) {
        var seen = Set<UInt32>()
        for i in 0..<count {
            let m = markerBuffer[i]
            guard m.kind != 0, m.model >= 0, m.hp >= 0 else { continue } // vehicles whose hit points are known
            seen.insert(m.object)
            var state = armor[m.object] ?? Armor()
            let turn = simd_quatf(ix: m.qx, iy: m.qy, iz: m.qz, r: m.qw) // in the game's own axes
            let position = SIMD3<Float>(m.x, m.y, m.z)
            if !state.frozen {
                var stage = Int32.min
                let n = Int(attachedBuffer.withUnsafeMutableBufferPointer {
                    openbf42ReplayArmorEffects(effects, m.model, m.hp, &stage, $0.baseAddress, Int32($0.count)) })
                if !state.known || stage != state.stage {
                    for l in state.emitters { stop(l) }
                    state.emitters = []
                    state.stage = stage
                    state.known = true
                    let base = Frame(position: position, right: turn.act([1, 0, 0]), up: turn.act([0, 1, 0]), forward: turn.act([0, 0, 1]),
                                     damage: m.health >= 0 ? 1 - m.health : 0)
                    for k in 0..<n {
                        let a = attachedBuffer[k]
                        guard a.effect >= 0, Int(a.effect) < templates.count else { continue }
                        let offset = SIMD3<Float>(a.x, a.y, a.z)
                        var frame = base
                        frame.position = base.at(offset)
                        for template in templates[Int(a.effect)] where forward || template.e.looping != 0 {
                            if template.e.probability < 1 && Float.random(in: 0..<1) >= template.e.probability { continue }
                            if let l = spawn(template, frame: frame, riding: true, priority: 3, root: root, world: world, metres: metres, place: place) {
                                l.local = offset + SIMD3<Float>(template.e.x, template.e.y, template.e.z)
                                state.emitters.append(l)
                            }
                        }
                    }
                }
                if m.hp <= 0.001 { state.frozen = true } // committed: a destroyed vehicle keeps its last effects
            }
            state.emitters.removeAll { $0.gone }
            for l in state.emitters {
                l.anchor = place(position + turn.act(l.local))
                l.entity.position = world.convert(position: l.anchor, to: root)
            }
            armor[m.object] = state
        }
        for (key, state) in armor where !seen.contains(key) {
            for l in state.emitters { stop(l) }
            armor[key] = nil
        }
    }
    // MARK: Vehicles' own effects (0.22.8)

    // As the game plays its springs' effects (wheel dust): a spring's effect runs while the ground under it is one
    // of the materials it works on and stops when it leaves them, and its emitters' rates go with the vehicle's
    // speed (intensityAtSpeed). Here a spring is on the ground when its vehicle stands within 1.5 m of it; the speed
    // is the vehicle's over the replay, smoothed. The emitters ride on the vehicle; the least of everything shown.
    private func keepWheels(_ effects: OpaquePointer, markers count: Int, t: Double, forward: Bool, root: Entity, world: Entity, metres: Float,
                            place: (SIMD3<Float>) -> SIMD3<Float>) {
        var seen = Set<UInt32>()
        var total = wheels.values.reduce(0) { sum, w in sum + w.emitters.values.reduce(0) { $0 + $1.count } }
        for i in 0..<count {
            let m = markerBuffer[i]
            guard m.kind != 0, m.model >= 0 else { continue }
            let n = Int(openbf42ReplayWheelEffectCount(effects, m.model))
            guard n > 0 else { continue }
            seen.insert(m.object)
            var state = wheels[m.object] ?? Wheels()
            let position = SIMD3<Float>(m.x, m.y, m.z)
            if forward, state.t >= 0, t > state.t + 1e-4 {
                let moved = simd_length(position - state.at) / Float(t - state.t)
                state.speed = moved.isFinite && moved < 400 ? state.speed + (moved - state.speed) * 0.3 : state.speed
            } else if !forward { state.speed = 0 }
            state.at = position; state.t = t
            let turn = simd_quatf(ix: m.qx, iy: m.qy, iz: m.qz, r: m.qw) // in the game's own axes
            let base = Frame(position: position, right: turn.act([1, 0, 0]), up: turn.act([0, 1, 0]), forward: turn.act([0, 0, 1]))
            for k in 0..<n {
                var a = OBRAttachedEffect()
                openbf42ReplayWheelEffect(effects, m.model, Int32(k), &a)
                let offset = SIMD3<Float>(a.x, a.y, a.z)
                let spot = base.at(offset)
                var height: Float = 0, material: Int32 = -1
                let ground = openbf42ReplayGroundAt(effects, spot.x, spot.z, &height, &material) != 0 && spot.y - height < 1.5
                let plays = forward && state.speed > 0.5 && ground && a.effect >= 0 && Int(a.effect) < templates.count
                    && openbf42ReplayWheelEffectWorksOn(effects, m.model, Int32(k), material) != 0
                var running = (state.emitters[k] ?? []).filter { !$0.gone }
                if !plays {
                    for l in running { stop(l) }
                    state.emitters[k] = nil
                    continue
                }
                if running.isEmpty && total < ReplayEffectsPlayer.maxWheelEmitters {
                    var frame = base
                    frame.position = spot
                    for template in templates[Int(a.effect)] {
                        if template.e.probability < 1 && Float.random(in: 0..<1) >= template.e.probability { continue }
                        if let l = spawn(template, frame: frame, riding: true, priority: -1, root: root, world: world, metres: metres, place: place) {
                            l.local = offset + SIMD3<Float>(template.e.x, template.e.y, template.e.z)
                            running.append(l)
                            total += 1
                        }
                    }
                }
                for l in running {
                    l.anchor = place(position + turn.act(l.local))
                    l.entity.position = world.convert(position: l.anchor, to: root)
                    // ParticleScene::interval: the rate times the carrier's speed over intensityAtSpeed
                    if l.atSpeed > 0, l.emitting {
                        // no more than the cap on one emitter's live particles, however fast it goes
                        let wanted = min(l.rate * state.speed / l.atSpeed, ReplayEffectsPlayer.mostParticles / max(l.life, 0.01))
                        let now = l.component.mainEmitter.birthRate
                        if abs(wanted - now) > max(0.25 * now, 0.5) {
                            l.component.mainEmitter.birthRate = wanted
                            l.entity.components.set(l.component)
                        }
                    }
                }
                state.emitters[k] = running
            }
            wheels[m.object] = state
        }
        for (key, state) in wheels where !seen.contains(key) {
            for list in state.emitters.values { for l in list { stop(l) } }
            wheels[key] = nil
        }
    }
}
