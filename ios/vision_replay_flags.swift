// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the game's own Conquest flags on the table. The bridge (replay_flags.mm) builds them from the
// level's files on the headset: each control point shows its template's pole and, for the team that holds it, that
// team's flag mesh with the game's texture (flags_o, HD when the Look tab says so), at true size, lit as the models
// are (ReplayMeshLighting) and drawn from both sides. The flag is skinned to its skeleton as a soldier is; its joints
// come from the bridge every frame, posed by the game's own FlagBlow clock in real time, so it waves on while the
// replay is paused, each flag from its own random start. A capture swaps the mesh at once; neutral shows the pole
// alone. Without them (the level's files lack the flag) the table keeps 0.22.8's pole and cloth.
//
// Each flag is an entity under the map ("flag <id>") with two children: "pole" and "cloth" (always there, hidden
// when the team shows no flag), so the first-person window finds and mirrors it (mirror(_:_:slow:)).
import Foundation
import RealityKit
import UIKit

// Marks a flag entity of the game's (not 0.22.8's), and a first-person copy already in the eye's light.
struct ReplayFlagMark: Component {}
struct ReplayFlagCopyLit: Component {}

@MainActor
final class ReplayFlagModels {
    private let flags: OpaquePointer               // the bridge's, owned by the models: alive while this is
    private var parts: [ModelEntity?] = []         // per part: its prototype (a pole, or a flag skinned to its joints)
    private var skinned: [Bool] = []               // per part: a flag the GPU skins
    private var orders: [Int: [Int]] = [:]         // per part: for each of the entity's joints, the bridge's
    private var jointPoses = [OBRJointPose](repeating: OBRJointPose(), count: 64)
    private var lastNow: Double = -1
    private static var registered = false
    // The first-person window draws every frame while a flag waves (0.22.9), as it does for swaying trees.
    private(set) static var waving = false

    private final class Shown {
        let root: Entity
        var cloth: ModelEntity
        var look = -1, part = -1
        var team: Int32 = .min
        var x: Float = .nan, z: Float = .nan
        var transforms: [Transform] = []
        init(root: Entity, cloth: ModelEntity) { self.root = root; self.cloth = cloth }
    }
    private var shown: [UInt32: Shown] = [:]

    private init(flags: OpaquePointer) { self.flags = flags }

    private static func register() {
        if registered { return }
        ReplayFlagMark.registerComponent(); ReplayFlagCopyLit.registerComponent(); registered = true
    }

    // The level's flags as RealityKit prototypes, once the models' prototypes are made (they share the models'
    // lighting materials). nil when the bridge has none (it logged why): the table draws 0.22.8's.
    static func build(_ models: OpaquePointer) async -> ReplayFlagModels? {
        guard let flags = openbf42ReplayModelsFlags(models) else {
            replayLog("[replay] flags: the game's flags are not available here; the 0.22.8 pole and cloth")
            return nil
        }
        register()
        let lighting = ReplayMeshLighting.shared
        func stale() -> Bool { lighting.owner != models } // a newer load took the shared materials over
        let templates = await lighting.load()
        if stale() { return nil }
        let made = ReplayFlagModels(flags: flags)

        // The textures, with their alpha for a cut-out or blended part, without it for a solid one (as the models').
        let textureCount = Int(openbf42ReplayFlagTextureCount(flags))
        var hasAlpha = [Bool](repeating: false, count: textureCount)
        for i in 0..<textureCount {
            var width: UInt32 = 0, height: UInt32 = 0
            hasAlpha[i] = openbf42ReplayFlagTextureMask(flags, Int32(i), &width, &height) != nil
        }
        func variant(_ info: OBRBatchInfo) -> ReplayMeshLighting.Variant {
            let index = Int(info.texture)
            guard index >= 0, index < textureCount, hasAlpha[index] else { return .solid }
            if info.transparent != 0 { return .blended }
            if info.alphaTest != 0 && info.alphaRef > 0 { return .cut }
            return .solid
        }
        let partCount = Int(openbf42ReplayFlagPartCount(flags))
        var wantsSolid = [Bool](repeating: false, count: textureCount), wantsAlpha = [Bool](repeating: false, count: textureCount)
        for p in 0..<partCount {
            for b in 0..<Int(openbf42ReplayFlagPartBatchCount(flags, Int32(p))) {
                var info = OBRBatchInfo()
                openbf42ReplayFlagPartBatchInfo(flags, Int32(p), Int32(b), &info)
                let index = Int(info.texture)
                guard index >= 0, index < textureCount else { continue }
                if variant(info) == .solid { wantsSolid[index] = true } else { wantsAlpha[index] = true }
            }
        }
        var textures = [TextureResource?](repeating: nil, count: textureCount)
        var alphaTextures = [TextureResource?](repeating: nil, count: textureCount)
        var masks = [TextureResource?](repeating: nil, count: textureCount)
        for i in 0..<textureCount {
            var width: UInt32 = 0, height: UInt32 = 0
            if let pixels = openbf42ReplayFlagTexture(flags, Int32(i), &width, &height), width > 0, height > 0 {
                if wantsSolid[i] || templates == nil {
                    textures[i] = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: false)
                }
                if wantsAlpha[i] && templates != nil {
                    alphaTextures[i] = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: true)
                }
            }
            if templates == nil, wantsAlpha[i], let mask = openbf42ReplayFlagTextureMask(flags, Int32(i), &width, &height), width > 0, height > 0 {
                masks[i] = try? await ReplayTable.texture(mask, width: Int(width), height: Int(height), alpha: false)
            }
        }
        if stale() { return nil }
        var greyPixel: [UInt8] = [153, 153, 153, 255]
        let grey = try? await ReplayTable.texture(&greyPixel, width: 1, height: 1, alpha: false, mipmaps: false)

        // A part's material: the models' own lighting, shared by texture and state (the flags' textures keyed apart
        // from the models'), else the plain texture, unlit.
        func materialFor(_ info: OBRBatchInfo, _ light: OBRBatchLight) -> (material: any RealityKit.Material, index: Int?) {
            let index = Int(info.texture)
            let known = index >= 0 && index < textureCount
            let kind = variant(info)
            if let templates {
                let texture = known ? (kind == .solid ? textures[index] : alphaTextures[index]) : nil
                let key = ReplayMeshLighting.Key(texture: known ? -1000 - Int32(index) : -1, variant: kind == .solid ? 0 : kind == .cut ? 1 : 2,
                                                 alphaRef: kind == .cut ? info.alphaRef : 0, twoSided: info.twoSided != 0,
                                                 depthWrite: light.depthWrite != 0, lit: light.lit != 0,
                                                 diffuse: SIMD3(light.diffuseR, light.diffuseG, light.diffuseB), soldier: false)
                if let shared = lighting.material(templates, key: key, variant: kind, texture: (texture ?? grey).map { ReplayTable.repeating($0) }) {
                    return (lighting.sharedMaterial(shared), shared)
                }
            }
            var material = UnlitMaterial()
            if known, let texture = textures[index] {
                material.color = .init(tint: .white, texture: ReplayTable.repeating(texture))
                if kind != .solid, let mask = masks[index] {
                    material.blending = .transparent(opacity: .init(texture: ReplayTable.repeating(mask)))
                    if kind == .cut { material.opacityThreshold = info.alphaRef }
                }
            } else {
                material.color = .init(tint: UIColor(white: 0.6, alpha: 1))
            }
            if info.twoSided != 0 { material.faceCulling = .none }
            return (material, nil)
        }

        var triangles = 0, flagsSkinned = 0, refused = 0
        for p in 0..<partCount {
            if stale() { return nil }
            var batches = [OBRBatchInfo](), looks = [any RealityKit.Material](), shared = [Int?]()
            for b in 0..<Int(openbf42ReplayFlagPartBatchCount(flags, Int32(p))) {
                var info = OBRBatchInfo(), light = OBRBatchLight()
                openbf42ReplayFlagPartBatchInfo(flags, Int32(p), Int32(b), &info)
                openbf42ReplayFlagPartBatchLight(flags, Int32(p), Int32(b), &light)
                batches.append(info)
                let look = materialFor(info, light)
                looks.append(look.material)
                shared.append(look.index)
                triangles += Int(info.indexCount) / 3
            }
            let jointCount = Int(openbf42ReplayFlagPartJointCount(flags, Int32(p)))
            var entity: ModelEntity?
            var skin = false
            if jointCount > 0 {
                if let result = await flagEntity(flags, part: p, joints: jointCount, batches: batches, looks: looks) {
                    entity = result.entity; skin = result.skinned
                    if skin { flagsSkinned += 1 } else { refused += 1 }
                }
            } else {
                entity = await poleEntity(flags, part: p, batches: batches, looks: looks)
            }
            if stale() { return nil }
            if let entity {
                entity.name = jointCount > 0 ? "cloth" : "pole"
                if !shared.contains(where: { $0 == nil }) { lighting.register(entity, materials: shared.compactMap { $0 }) }
            }
            made.parts.append(entity)
            made.skinned.append(skin)
            await Task.yield()
        }
        openbf42ReplayFlagsReleaseGeometry(flags) // RealityKit has its own copies; the looks and the waves stay
        var line = "[replay] flags on the table: \(Int(openbf42ReplayFlagLookCount(flags))) templates, \(partCount) parts (\(flagsSkinned) waving"
        if refused > 0 { line += ", \(refused) refused as skinned meshes and hanging still" }
        line += "), \(triangles) triangles, \(textureCount) textures, " + (templates != nil ? "lit as the game lights them" : "plain textures")
        replayLog(line)
        return made
    }

    // A pole: its batches as the parts of one mesh, each with its material.
    private static func poleEntity(_ flags: OpaquePointer, part p: Int, batches: [OBRBatchInfo], looks: [any RealityKit.Material]) async -> ModelEntity? {
        var descriptors = [MeshDescriptor]()
        for (b, batch) in batches.enumerated() {
            let n = Int(batch.vertexCount), count = Int(batch.indexCount)
            guard n > 0, count >= 3,
                  let pp = openbf42ReplayFlagPartBatchPositions(flags, Int32(p), Int32(b)),
                  let nm = openbf42ReplayFlagPartBatchNormals(flags, Int32(p), Int32(b)),
                  let uv = openbf42ReplayFlagPartBatchUVs(flags, Int32(p), Int32(b)),
                  let idx = openbf42ReplayFlagPartBatchIndices(flags, Int32(p), Int32(b)) else { continue }
            var descriptor = MeshDescriptor(name: "flag part \(p) batch \(b)")
            descriptor.positions = MeshBuffers.Positions((0..<n).map { SIMD3<Float>(pp[3 * $0], pp[3 * $0 + 1], pp[3 * $0 + 2]) })
            descriptor.normals = MeshBuffers.Normals((0..<n).map { SIMD3<Float>(nm[3 * $0], nm[3 * $0 + 1], nm[3 * $0 + 2]) })
            descriptor.textureCoordinates = MeshBuffers.TextureCoordinates((0..<n).map { SIMD2<Float>(uv[2 * $0], 1 - uv[2 * $0 + 1]) })
            descriptor.primitives = .triangles(Array(UnsafeBufferPointer(start: idx, count: count)))
            descriptor.materials = .allFaces(UInt32(b))
            descriptors.append(descriptor)
        }
        guard !descriptors.isEmpty, let mesh = try? await MeshResource(from: descriptors) else { return nil }
        return ModelEntity(mesh: mesh, materials: looks)
    }

    // A flag: its batches as the parts of one mesh skinned to its joints (none with a parent: each joint's transform is
    // its place on the flag's node), as a soldier's (vision_replay_models.swift). Should RealityKit refuse the skinned
    // mesh, the same vertices at rest, hanging still.
    private static func flagEntity(_ flags: OpaquePointer, part p: Int, joints jointCount: Int, batches: [OBRBatchInfo],
                                   looks: [any RealityKit.Material]) async -> (entity: ModelEntity, skinned: Bool)? {
        let skeletonID = "flag \(p)"
        var joints = [MeshResource.Skeleton.Joint]()
        for j in 0..<jointCount {
            var bind = OBRJointPose(), rest = OBRJointPose()
            openbf42ReplayFlagPartJointInfo(flags, Int32(p), Int32(j), &bind, &rest)
            let name = String(cString: openbf42ReplayFlagPartJointName(flags, Int32(p), Int32(j)))
            joints.append(MeshResource.Skeleton.Joint(name: name, parentIndex: nil,
                                                      inverseBindPoseMatrix: ReplayModelAnimator.transform(bind).matrix.inverse,
                                                      restPoseTransform: ReplayModelAnimator.transform(rest)))
        }
        var parts = [MeshResource.Part]()
        var still = [MeshDescriptor]()
        for (b, batch) in batches.enumerated() {
            let n = Int(batch.vertexCount), count = Int(batch.indexCount)
            guard n > 0, count >= 3,
                  let pp = openbf42ReplayFlagPartBatchPositions(flags, Int32(p), Int32(b)),
                  let nm = openbf42ReplayFlagPartBatchNormals(flags, Int32(p), Int32(b)),
                  let uv = openbf42ReplayFlagPartBatchUVs(flags, Int32(p), Int32(b)),
                  let idx = openbf42ReplayFlagPartBatchIndices(flags, Int32(p), Int32(b)),
                  let jp = openbf42ReplayFlagPartBatchJoints(flags, Int32(p), Int32(b)),
                  let wp = openbf42ReplayFlagPartBatchWeights(flags, Int32(p), Int32(b)) else { continue }
            let positions = (0..<n).map { SIMD3<Float>(pp[3 * $0], pp[3 * $0 + 1], pp[3 * $0 + 2]) }
            let normals = (0..<n).map { SIMD3<Float>(nm[3 * $0], nm[3 * $0 + 1], nm[3 * $0 + 2]) }
            let uvs = (0..<n).map { SIMD2<Float>(uv[2 * $0], 1 - uv[2 * $0 + 1]) } // the game's v runs down the image
            var influences = [MeshJointInfluence]()
            influences.reserveCapacity(n * 4)
            for v in 0..<n {
                for k in 0..<4 { influences.append(MeshJointInfluence(jointIndex: min(Int(jp[4 * v + k]), jointCount - 1), weight: wp[4 * v + k])) }
            }
            let indices = Array(UnsafeBufferPointer(start: idx, count: count))
            var part = MeshResource.Part(id: "flag \(p) part \(b)", materialIndex: b)
            part.positions = MeshBuffers.Positions(positions)
            part.normals = MeshBuffers.Normals(normals)
            part.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
            part.triangleIndices = MeshBuffers.TriangleIndices(indices)
            part.jointInfluences = MeshResource.JointInfluences(influences: MeshBuffers.JointInfluences(influences), influencesPerVertex: 4)
            part.skeletonID = skeletonID
            parts.append(part)
            var descriptor = MeshDescriptor(name: "flag \(p) part \(b)")
            descriptor.positions = MeshBuffers.Positions(positions) // the joints rest where they were bound
            descriptor.normals = MeshBuffers.Normals(normals)
            descriptor.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
            descriptor.primitives = .triangles(indices)
            descriptor.materials = .allFaces(UInt32(b))
            still.append(descriptor)
        }
        guard !parts.isEmpty else { return nil }
        var contents = MeshResource.Contents()
        contents.skeletons = MeshSkeletonCollection([MeshResource.Skeleton(id: skeletonID, joints: joints)])
        contents.models = MeshModelCollection([MeshResource.Model(id: "flag \(p) model", parts: parts)])
        contents.instances = MeshInstanceCollection([MeshResource.Instance(id: "flag \(p) instance", model: "flag \(p) model")])
        do {
            let mesh = try await MeshResource(from: contents)
            return (ModelEntity(mesh: mesh, materials: looks), true)
        } catch {
            replayLog("[replay] flags: part \(p): the skinned mesh was refused (\(error)); it hangs still")
        }
        guard let mesh = try? await MeshResource(from: still) else { return nil }
        return (ModelEntity(mesh: mesh, materials: looks), false)
    }

    // MARK: On the table

    // The round's flags at the replay's moment (from ReplayTable.show): each at its control point with its template's
    // pole, and the holding team's flag (none for neutral). place: BF metres to the map's own.
    func show(_ buffer: [OBRFlag], count: Int, in world: Entity, place: (Float, Float, Float) -> SIMD3<Float>) {
        var seen = Set<UInt32>()
        for i in 0..<min(count, buffer.count) {
            let f = buffer[i]
            seen.insert(f.id)
            let flag: Shown
            if let known = shown[f.id] {
                flag = known
            } else {
                let root = Entity()
                root.name = "flag \(f.id)"
                root.components.set(ReplayFlagMark())
                let cloth = ModelEntity() // nothing until a team shows a flag; always there for the first-person window
                cloth.name = "cloth"
                cloth.isEnabled = false
                root.addChild(cloth)
                world.addChild(root)
                flag = Shown(root: root, cloth: cloth)
                shown[f.id] = flag
            }
            // Its template: matched by where it stands, again only if it moves.
            if flag.look < 0 || abs(f.x - flag.x) > 1 || abs(f.z - flag.z) > 1 {
                flag.x = f.x; flag.z = f.z
                let look = Int(openbf42ReplayFlagLookAt(flags, f.x, f.y, f.z))
                if look != flag.look {
                    flag.look = look
                    flag.team = .min
                    setPole(flag)
                }
            }
            if f.team != flag.team {
                flag.team = f.team
                setCloth(flag)
            }
            flag.root.position = place(f.x, f.y, f.z)
            if !flag.root.isEnabled { flag.root.isEnabled = true }
        }
        for (id, flag) in shown where !seen.contains(id) && flag.root.isEnabled { flag.root.isEnabled = false }
    }

    private func prototype(_ part: Int) -> ModelEntity? { part >= 0 && part < parts.count ? parts[part] : nil }

    private func setPole(_ flag: Shown) {
        for child in Array(flag.root.children) where child.name == "pole" { child.removeFromParent() }
        if let pole = prototype(Int(openbf42ReplayFlagLookPole(flags, Int32(flag.look)))) {
            flag.root.addChild(pole.clone(recursive: true))
        }
    }

    // A capture swaps the flag at once (ControlPoint::setTeamGeometry); a team with none shows the pole alone.
    private func setCloth(_ flag: Shown) {
        var place = OBRFlagPlace()
        let part = Int(openbf42ReplayFlagLookCloth(flags, Int32(flag.look), flag.team, &place))
        guard let source = prototype(part) else {
            flag.cloth.isEnabled = false
            return
        }
        if part != flag.part {
            let cloth = source.clone(recursive: true)
            cloth.name = "cloth"
            flag.cloth.removeFromParent()
            flag.root.addChild(cloth)
            flag.cloth = cloth
            flag.part = part
            flag.transforms = []
        }
        flag.cloth.transform = Transform(scale: SIMD3(place.sx, place.sy, place.sz), rotation: simd_quatf(ix: place.qx, iy: place.qy, iz: place.qz, r: place.qw),
                                         translation: SIMD3(place.x, place.y, place.z))
        flag.cloth.isEnabled = true
    }

    // Every frame (from ReplayTable.updateFog), paused too: each shown flag's joints after the real time since the
    // last frame, from the bridge's FlagBlow clock. A hidden flag's clock stands still, as the game's.
    func animate(now: Double) {
        let dt = lastNow < 0 || now < lastNow ? 0 : min(now - lastNow, 0.25)
        lastNow = now
        var any = false
        for (id, flag) in shown where flag.root.isEnabled && flag.cloth.isEnabled {
            guard flag.part >= 0, flag.part < skinned.count, skinned[flag.part] else { continue }
            let written = Int(jointPoses.withUnsafeMutableBufferPointer {
                openbf42ReplayFlagPose(flags, id, Int32(flag.look), Float(dt), $0.baseAddress, Int32($0.count))
            })
            guard written > 0 else { continue }
            guard let order = jointOrder(flag.part, flag.cloth) else { continue }
            any = true
            if flag.transforms.count != order.count { flag.transforms = flag.cloth.jointTransforms }
            if flag.transforms.count != order.count { flag.transforms = [Transform](repeating: .identity, count: order.count) }
            for k in 0..<order.count {
                let j = order[k]
                if j >= 0 && j < written { flag.transforms[k] = ReplayModelAnimator.transform(jointPoses[j]) }
            }
            flag.cloth.jointTransforms = flag.transforms
        }
        ReplayFlagModels.waving = any
    }

    // The entity's joints (as RealityKit lists them, perhaps behind a path) to the bridge's ("j<index>"), once a part.
    private func jointOrder(_ part: Int, _ entity: ModelEntity) -> [Int]? {
        if let known = orders[part] { return known.isEmpty ? nil : known }
        let names = entity.jointNames
        guard !names.isEmpty else {
            orders[part] = []
            replayLog("[replay] flags: part \(part) lists no joints; it hangs still")
            return nil
        }
        var index = [String: Int]()
        for j in 0..<Int(openbf42ReplayFlagPartJointCount(flags, Int32(part))) {
            index[String(cString: openbf42ReplayFlagPartJointName(flags, Int32(part), Int32(j)))] = j
        }
        let order = names.map { name in index[name] ?? index[String(name.split(separator: "/").last ?? "")] ?? -1 }
        orders[part] = order
        return order
    }

    // Lets go of the flags (the table is cleared; the bridge's go with the models).
    func clear() {
        for flag in shown.values { flag.root.removeFromParent() }
        shown = [:]
        ReplayFlagModels.waving = false
    }

    // MARK: The first-person window

    // A flag's copy in the first-person window (vision_replay_eyes.swift mirror) follows the table's. The game's flag:
    // its copy in the eye's own light once, then each frame whether the flag shows, its mesh when a capture swapped it,
    // and its joints (as the soldiers' are copied). 0.22.8's cloth: its colour, twice a second (slow).
    static func mirror(_ source: Entity, _ copy: Entity, slow: Bool) {
        guard let cloth = source.children.first(where: { $0.name == "cloth" }),
              var copyCloth = copy.children.first(where: { $0.name == "cloth" }) else { return }
        register() // before a component of ours is looked for
        guard source.components.has(ReplayFlagMark.self) else {
            if slow, let model = cloth.components[ModelComponent.self] { copyCloth.components.set(model) }
            return
        }
        let lighting = ReplayMeshLighting.shared
        if !copy.components.has(ReplayFlagCopyLit.self) {
            copy.components.set(ReplayFlagCopyLit())
            lighting.relight(copy, sun: lighting.tableSun) // the eye's world is unturned
        }
        // Another template's pole (the flag moved to another control point): copied again.
        let pole = source.children.first(where: { $0.name == "pole" }), copyPole = copy.children.first(where: { $0.name == "pole" })
        if pole?.components[ModelComponent.self]?.mesh !== copyPole?.components[ModelComponent.self]?.mesh {
            copyPole?.removeFromParent()
            if let pole {
                let fresh = pole.clone(recursive: true)
                copy.addChild(fresh)
                lighting.relight(fresh, sun: lighting.tableSun)
            }
        }
        if copyCloth.isEnabled != cloth.isEnabled { copyCloth.isEnabled = cloth.isEnabled }
        guard cloth.isEnabled, let model = cloth.components[ModelComponent.self] else { return }
        if copyCloth.components[ModelComponent.self]?.mesh !== model.mesh { // a capture: the new flag, copied whole
            let fresh = cloth.clone(recursive: true)
            copyCloth.removeFromParent()
            copy.addChild(fresh)
            lighting.relight(fresh, sun: lighting.tableSun)
            copyCloth = fresh
        }
        if copyCloth.transform != cloth.transform { copyCloth.transform = cloth.transform }
        if let skin = cloth as? ModelEntity, let copySkin = copyCloth as? ModelEntity {
            let joints = skin.jointTransforms
            if !joints.isEmpty, joints.count == copySkin.jointTransforms.count { copySkin.jointTransforms = joints }
        }
    }
}
