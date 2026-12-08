// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the followed player's weapon in first person, as Skandia's replay viewer shows it: the game's
// own first-person arms (his nation's sleeves) holding his weapon, hung under the first-person window's eye where the
// game hangs them and animated from the recording. The bridge (replay_viewmodel.mm) builds the rigs from the game files
// on the headset and poses them each frame; here each rig is one ModelEntity skinned to its joints (as the soldiers'
// prototypes are, vision_replay_models.swift), lit by the models' own material (ReplayMeshLighting, the eye's set).
//
// Wiring (the first-person window does it):
//   - after the models' prototypes are made: `await ReplayViewModel.shared.prepare(models: models, replay: replay)`, in
//     the loading task (the recording must outlive the call);
//   - `ReplayViewModel.shared.root` under the eye camera (its "viewmodel anchor": the camera's own frame, unscaled);
//   - every frame drawn: `update(pid:t:now:worldFov:visible:)` (worldFov: the camera's vertical FOV in degrees;
//     visible: the window shows first person on foot), before the render;
//   - `reset()` before the recording or the models are freed.
//
// The game draws its first-person pass with its own lens (set1pFov, 0.47 rad vertical in vanilla) over the world. The
// window draws everything through one camera, so the rig is stretched across the view by tan(worldFov/2) /
// tan(fov1p/2) (the `lens` entity's x and y scale), which puts every part on the screen where the game's own lens puts
// it. The window's near plane (0.2 m) is four times the game's first-person one (0.05 m): the whole rig is also scaled
// out from the eye, on all three axes alike, until the nearest part the game shows is just beyond it; a scale about the
// eye changes nothing on the screen. Both are the bridge's (src/replay_viewmodel.hpp fovScale, nearScale).
import Foundation
import RealityKit
import UIKit

@MainActor
final class ReplayViewModel {
    static let shared = ReplayViewModel()

    // Parent it under the eye camera: its frame is the camera's (x right, y up, -z ahead), metres.
    let root = Entity()
    // The window's near plane on foot (metres): the rig is kept beyond it.
    var nearPlane: Float = 0.2
    // While the followed player zooms, the weapon's zoomed world FOV (degrees, vertical), for the window's lens to ease
    // toward (the game's zoomFov); nil otherwise. Known from the frame's update on, whether or not the rig shows.
    private(set) var zoomFov: Float?
    // Why nothing is drawn (the bridge's word), nil while the rig shows.
    private(set) var hiddenReason: String?

    private let lens = Entity()                // the lens and near-plane scale, under root
    private var models: OpaquePointer?         // OBRViewModels
    private var replay: OpaquePointer?         // OBRReplay, the caller's
    private var rigs: [ModelEntity?] = []      // per bridge rig
    private var jointOrder: [[Int]] = []       // per rig: for each of the entity's joints, the bridge's joint
    private var jointTransforms: [[Transform]] = []
    private var armsPoses = [OBRJointPose](), weaponPoses = [OBRJointPose]()
    private var shownArms = -1, shownWeapon = -1
    private var token = 0
    private var lastHidden: Int32 = -1
    private var unlisted = Set<Int>()

    private init() {
        root.name = "replay viewmodel"
        lens.name = "replay viewmodel lens"
        root.addChild(lens)
        root.isEnabled = false
    }

    // Builds every rig the recording can need: the bridge's (on a loading task), then their meshes and materials.
    // `models`: the recording's models (OBRModels, whose build owns ReplayMeshLighting's shared materials); `replay`: the
    // recording (OBRReplay). Call it after ReplayModelPrototypes.build, and await it before freeing either.
    func prepare(models: OpaquePointer, replay: OpaquePointer) async {
        reset()
        preparing = replay
        let mine = token
        let lighting = ReplayMeshLighting.shared
        func stale() -> Bool { mine != token || lighting.owner != models }
        let mod = String(cString: openbf42ReplayMod(replay)), level = String(cString: openbf42ReplayLevel(replay))
        let mode = ReplayModel.modeDirectory(String(cString: openbf42ReplayMode(replay)))
        let hd: Int32 = ReplayModel.shared.hdTextures ? 1 : 0
        let address = UInt(bitPattern: replay)
        let started = Date()
        let made = await Task.detached(priority: .userInitiated) { () -> (UInt, String) in
            var error = [CChar](repeating: 0, count: 512)
            guard let recording = OpaquePointer(bitPattern: address) else { return (0, "no recording") }
            let built = openbf42ReplayLoadViewModels(mod, level, mode, recording, hd, &error, Int32(error.count))
            return (UInt(bitPattern: built), String(cString: error))
        }.value
        guard let built = OpaquePointer(bitPattern: made.0) else {
            replayLog("[replay] viewmodel: nothing to show in first person: \(made.1)")
            return
        }
        if stale() { openbf42ReplayFreeViewModels(built); return }

        let templates = await lighting.load()
        if stale() { openbf42ReplayFreeViewModels(built); return }
        // The textures, made once for every rig (as the models': a cut-out or blended part's keeps its alpha).
        let textureCount = Int(openbf42ReplayViewTextureCount(built))
        var hasAlpha = [Bool](repeating: false, count: textureCount)
        for i in 0..<textureCount {
            var width: UInt32 = 0, height: UInt32 = 0
            hasAlpha[i] = openbf42ReplayViewTextureMask(built, Int32(i), &width, &height) != nil
        }
        func variant(_ info: OBRBatchInfo) -> ReplayMeshLighting.Variant {
            let index = Int(info.texture)
            guard index >= 0, index < textureCount, hasAlpha[index] else { return .solid }
            if info.transparent != 0 { return .blended }
            if info.alphaTest != 0 && info.alphaRef > 0 { return .cut }
            return .solid
        }
        var textures = [TextureResource?](repeating: nil, count: textureCount)
        var alphaTextures = [TextureResource?](repeating: nil, count: textureCount)
        var masks = [TextureResource?](repeating: nil, count: textureCount)
        for i in 0..<textureCount {
            if stale() { openbf42ReplayFreeViewModels(built); return }
            var width: UInt32 = 0, height: UInt32 = 0
            if let pixels = openbf42ReplayViewTexture(built, Int32(i), &width, &height), width > 0, height > 0 {
                textures[i] = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: false)
                if hasAlpha[i] && templates != nil {
                    alphaTextures[i] = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: true)
                }
            }
            if templates == nil, hasAlpha[i], let mask = openbf42ReplayViewTextureMask(built, Int32(i), &width, &height), width > 0, height > 0 {
                masks[i] = try? await ReplayTable.texture(mask, width: Int(width), height: Int(height), alpha: false)
            }
        }
        var greyPixel: [UInt8] = [153, 153, 153, 255]
        let grey = try? await ReplayTable.texture(&greyPixel, width: 1, height: 1, alpha: false, mipmaps: false)
        // A part's material: the models' lighting (the arms as a soldier's, the weapon as a mesh's), else plain texture.
        // Its textures are this module's, so their shared keys are numbered apart from the models' (below -1000).
        func materialFor(_ info: OBRBatchInfo, _ light: OBRBatchLight, soldier: Bool) -> (material: any RealityKit.Material, index: Int?) {
            let index = Int(info.texture)
            let known = index >= 0 && index < textureCount
            let kind = variant(info)
            if let templates {
                let texture = known ? (kind == .solid ? textures[index] : alphaTextures[index]) : nil
                let key = ReplayMeshLighting.Key(texture: known ? Int32(-1000 - index) : -1, variant: kind == .solid ? 0 : kind == .cut ? 1 : 2,
                                                 alphaRef: kind == .cut ? info.alphaRef : 0, twoSided: info.twoSided != 0,
                                                 depthWrite: light.depthWrite != 0, lit: light.lit != 0,
                                                 diffuse: SIMD3(light.diffuseR, light.diffuseG, light.diffuseB), soldier: soldier)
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

        let rigCount = Int(openbf42ReplayViewRigCount(built))
        var entities = [ModelEntity?]()
        var orders = [[Int]]()
        var most = 1, arms = 0, weapons = 0, triangles = 0, refused = 0
        // A load that stops part way takes the rigs it already hung under the lens with it (0.22.9 review).
        let abandon = { for entity in entities { entity?.removeFromParent() }; openbf42ReplayFreeViewModels(built) }
        for r in 0..<rigCount {
            if stale() { abandon(); return }
            var info = OBRViewRigInfo()
            openbf42ReplayViewRigInfo(built, Int32(r), &info)
            most = max(most, Int(info.jointCount))
            var looks = [any RealityKit.Material]()
            var shared = [Int?]()
            var batches = [OBRBatchInfo]()
            for b in 0..<Int(info.batchCount) {
                var batch = OBRBatchInfo()
                openbf42ReplayViewBatchInfo(built, Int32(r), Int32(b), &batch)
                var light = OBRBatchLight()
                openbf42ReplayViewBatchLight(built, Int32(r), Int32(b), &light)
                batches.append(batch)
                let look = materialFor(batch, light, soldier: info.kind == 0)
                looks.append(look.material)
                shared.append(look.index)
            }
            let entity = await ReplayViewModel.rigEntity(built, rig: r, joints: Int(info.jointCount), batches: batches, looks: looks)
            if stale() { abandon(); return }
            guard let entity else {
                refused += 1
                entities.append(nil); orders.append([])
                continue
            }
            let name = String(cString: openbf42ReplayViewRigName(built, Int32(r)))
            entity.name = (info.kind == 0 ? "viewmodel arms " : "viewmodel weapon ") + name
            entity.isEnabled = false
            // The eye's own set of the shared materials (the eye's world is unturned: the sun in the table's frame).
            if !shared.contains(where: { $0 == nil }) {
                entity.components.set(ReplayModelLook(materials: shared.compactMap { $0 }))
                lighting.relight(entity, sun: lighting.tableSun)
            }
            lens.addChild(entity)
            entities.append(entity)
            orders.append(ReplayViewModel.order(entity, built, rig: r, joints: Int(info.jointCount)))
            if info.kind == 0 { arms += 1 } else { weapons += 1 }
            triangles += batches.reduce(0) { $0 + Int($1.indexCount) / 3 }
            await Task.yield()
        }
        openbf42ReplayViewReleaseGeometry(built) // RealityKit has its own copies; posing needs none of it
        self.models = built
        self.replay = replay
        rigs = entities
        jointOrder = orders
        jointTransforms = entities.map { $0?.jointTransforms ?? [] }
        armsPoses = [OBRJointPose](repeating: OBRJointPose(), count: most)
        weaponPoses = [OBRJointPose](repeating: OBRJointPose(), count: most)
        let seconds = String(format: "%.1f", Date().timeIntervalSince(started))
        let look: String = templates != nil ? "lit as the game lights them" : "plain textures"
        let left: String = refused > 0 ? ", \(refused) refused" : ""
        replayLog("[replay] viewmodel: \(arms) arms and \(weapons) weapons ready under the eye, \(triangles) triangles, \(look)\(left) (\(seconds) s)")
    }

    // Every frame the first-person window draws, before the render: the followed player's rig at t (the recording's
    // clock), eased in real time (now, seconds), through the camera's vertical FOV (worldFov, degrees); hidden when not
    // `visible` (any view but first person on foot) and whenever the game would hide it.
    func update(pid: Int32, t: Double, now: Double, worldFov: Float, visible: Bool) {
        guard let models, let replay else { hide(nil); return }
        var frame = OBRViewFrame()
        let near = nearPlane
        let arms = armsPoses.count, weapon = weaponPoses.count
        let shown = armsPoses.withUnsafeMutableBufferPointer { a in
            weaponPoses.withUnsafeMutableBufferPointer { w in
                openbf42ReplayViewModelPose(models, replay, pid, t, now, worldFov, visible ? 1 : 0, near, &frame,
                                            a.baseAddress, Int32(arms), w.baseAddress, Int32(weapon))
            }
        }
        zoomFov = frame.zoomFov > 0 ? frame.zoomFov : nil
        let armsRig = Int(frame.arms), weaponRig = Int(frame.weapon)
        guard shown != 0, weaponRig >= 0, weaponRig < rigs.count, let weaponEntity = rigs[weaponRig],
              armsRig < 0 || (armsRig < rigs.count && rigs[armsRig] != nil) else {
            hide(frame.hidden)
            return
        }
        if shownArms != armsRig || shownWeapon != weaponRig {
            if shownArms >= 0, shownArms < rigs.count { rigs[shownArms]?.isEnabled = false }
            if shownWeapon >= 0, shownWeapon < rigs.count { rigs[shownWeapon]?.isEnabled = false }
            shownArms = armsRig
            shownWeapon = weaponRig
        }
        lens.scale = SIMD3<Float>(frame.scaleAcross, frame.scaleAcross, frame.scaleAlong)
        if armsRig >= 0, let armsEntity = rigs[armsRig] {
            pose(armsEntity, rig: armsRig, poses: armsPoses)
            if !armsEntity.isEnabled { armsEntity.isEnabled = true }
        }
        pose(weaponEntity, rig: weaponRig, poses: weaponPoses)
        if !weaponEntity.isEnabled { weaponEntity.isEnabled = true }
        if !root.isEnabled { root.isEnabled = true }
        hiddenReason = nil
        lastHidden = 0
    }

    // Lets go of the rigs and the bridge's models (a new recording, a closed one). Stops a prepare under way.
    // A load that stops lets go of the weapons only if they are its own (0.22.9 review): a newer recording's load may
    // already be making or holding its own.
    private var preparing: OpaquePointer?
    func reset(for recording: OpaquePointer) {
        if preparing == recording || replay == recording { reset() }
    }

    func reset() {
        preparing = nil
        token += 1
        for rig in rigs { rig?.removeFromParent() }
        rigs = []
        jointOrder = []
        jointTransforms = []
        armsPoses = []
        weaponPoses = []
        shownArms = -1
        shownWeapon = -1
        unlisted = []
        if let models { openbf42ReplayFreeViewModels(models) }
        models = nil
        replay = nil
        root.isEnabled = false
        zoomFov = nil
        hiddenReason = nil
        lastHidden = -1
    }

    private func hide(_ hidden: Int32?) {
        if root.isEnabled { root.isEnabled = false }
        let code = hidden ?? -1
        if code != lastHidden {
            lastHidden = code
            hiddenReason = hidden.map { String(cString: openbf42ReplayViewHiddenName($0)) } ?? "nothing prepared"
        }
    }

    // The bridge's joints onto a rig's entity (its joints matched once by name, "j<index>").
    private func pose(_ entity: ModelEntity, rig: Int, poses: [OBRJointPose]) {
        guard rig < jointOrder.count else { return }
        let order = jointOrder[rig]
        guard !order.isEmpty else {
            if unlisted.insert(rig).inserted { replayLog("[replay] viewmodel: rig \(rig) lists no joints; it stays as it was built") }
            return
        }
        var transforms = jointTransforms[rig]
        jointTransforms[rig] = [] // uniquely held while it is filled
        if transforms.count != order.count { transforms = [Transform](repeating: .identity, count: order.count) }
        for k in 0..<order.count {
            let j = order[k]
            if j >= 0 && j < poses.count { transforms[k] = ReplayModelAnimator.transform(poses[j]) }
        }
        entity.jointTransforms = transforms
        jointTransforms[rig] = transforms
    }

    private static func order(_ entity: ModelEntity, _ models: OpaquePointer, rig: Int, joints: Int) -> [Int] {
        let names = entity.jointNames
        guard !names.isEmpty else { return [] }
        var index = [String: Int]()
        for j in 0..<joints { index[String(cString: openbf42ReplayViewJointName(models, Int32(rig), Int32(j)))] = j }
        let order = names.map { name in index[name] ?? index[String(name.split(separator: "/").last ?? "")] ?? -1 }
        let missing = order.filter { $0 < 0 }.count
        if missing > 0 { replayLog("[replay] viewmodel: rig \(rig): \(names.count) joints on the entity, \(missing) unknown; those stay at rest") }
        return order
    }

    // A rig: its batches as the parts of one mesh skinned to its joints (none with a parent; each transform is the joint's
    // place in the eye's frame), as a soldier's prototype is made. nil when RealityKit refuses it (logged).
    private static func rigEntity(_ models: OpaquePointer, rig r: Int, joints jointCount: Int, batches: [OBRBatchInfo],
                                  looks: [any RealityKit.Material]) async -> ModelEntity? {
        guard jointCount > 0 else { return nil }
        let skeletonID = "viewmodel \(r)"
        var joints = [MeshResource.Skeleton.Joint]()
        joints.reserveCapacity(jointCount)
        for j in 0..<jointCount {
            var bind = OBRJointPose(), rest = OBRJointPose()
            openbf42ReplayViewJointInfo(models, Int32(r), Int32(j), &bind, &rest)
            let name = String(cString: openbf42ReplayViewJointName(models, Int32(r), Int32(j)))
            joints.append(MeshResource.Skeleton.Joint(name: name, parentIndex: nil,
                                                      inverseBindPoseMatrix: ReplayModelAnimator.transform(bind).matrix.inverse,
                                                      restPoseTransform: ReplayModelAnimator.transform(rest)))
        }
        var parts = [MeshResource.Part]()
        for (b, batch) in batches.enumerated() {
            let n = Int(batch.vertexCount), indexCount = Int(batch.indexCount)
            guard n > 0, indexCount >= 3,
                  let p = openbf42ReplayViewBatchPositions(models, Int32(r), Int32(b)),
                  let nm = openbf42ReplayViewBatchNormals(models, Int32(r), Int32(b)),
                  let uv = openbf42ReplayViewBatchUVs(models, Int32(r), Int32(b)),
                  let idx = openbf42ReplayViewBatchIndices(models, Int32(r), Int32(b)),
                  let jp = openbf42ReplayViewBatchJoints(models, Int32(r), Int32(b)),
                  let wp = openbf42ReplayViewBatchWeights(models, Int32(r), Int32(b)) else { continue }
            var positions = [SIMD3<Float>](), normals = [SIMD3<Float>](), uvs = [SIMD2<Float>]()
            var influences = [MeshJointInfluence]()
            positions.reserveCapacity(n); normals.reserveCapacity(n); uvs.reserveCapacity(n); influences.reserveCapacity(n * 4)
            for v in 0..<n {
                positions.append(SIMD3<Float>(p[3 * v], p[3 * v + 1], p[3 * v + 2]))
                normals.append(SIMD3<Float>(nm[3 * v], nm[3 * v + 1], nm[3 * v + 2]))
                uvs.append(SIMD2<Float>(uv[2 * v], 1 - uv[2 * v + 1])) // the game's v runs down the image, RealityKit's up
                for k in 0..<4 {
                    influences.append(MeshJointInfluence(jointIndex: min(Int(jp[4 * v + k]), jointCount - 1), weight: wp[4 * v + k]))
                }
            }
            var part = MeshResource.Part(id: "viewmodel \(r) part \(b)", materialIndex: b)
            part.positions = MeshBuffers.Positions(positions)
            part.normals = MeshBuffers.Normals(normals)
            part.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
            part.triangleIndices = MeshBuffers.TriangleIndices(Array(UnsafeBufferPointer(start: idx, count: indexCount)))
            part.jointInfluences = MeshResource.JointInfluences(influences: MeshBuffers.JointInfluences(influences), influencesPerVertex: 4)
            part.skeletonID = skeletonID
            parts.append(part)
        }
        guard !parts.isEmpty else { return nil }
        var contents = MeshResource.Contents()
        contents.skeletons = MeshSkeletonCollection([MeshResource.Skeleton(id: skeletonID, joints: joints)])
        contents.models = MeshModelCollection([MeshResource.Model(id: "viewmodel \(r) model", parts: parts)])
        contents.instances = MeshInstanceCollection([MeshResource.Instance(id: "viewmodel \(r) instance", model: "viewmodel \(r) model")])
        do {
            let mesh = try await MeshResource(from: contents) // made off the main thread
            return ModelEntity(mesh: mesh, materials: looks)
        } catch {
            replayLog("[replay] viewmodel: rig \(r): the skinned mesh was refused (\(error)); it is left out")
            return nil
        }
    }
}
