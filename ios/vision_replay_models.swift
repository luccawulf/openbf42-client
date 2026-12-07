// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.6): the soldiers' and vehicles' own models on the table. The bridge (replay_models.mm)
// builds each model the recording needs from the game files on the headset, at true scale and already in the
// table's handedness; here each becomes one prototype entity that the markers clone and pose.
// 0.22.7: a prototype is a tree, one child entity per moving part ("part:<template>:<group>": turrets, guns,
// wheels, propeller levels) hanging from the part it rides on; ReplayModelAnimator turns them each frame.
// A soldier's prototype is one ModelEntity skinned to his skeleton (the bridge's joints, none with a parent),
// whose joints ReplayModelAnimator sets each frame from openbf42ReplaySoldierPose: the GPU moves the vertices.
import Foundation
import RealityKit
import UIKit

@MainActor
enum ReplayModelPrototypes {
    // One prototype entity per model key (nil when it has no batches), true scale, origin at the object.
    static func build(_ models: OpaquePointer) async -> [Entity?] {
        // The textures are shared by every model: made once, as the buildings' are (ReplayTable.addStatics).
        let textureCount = Int(openbf42ReplayModelsTextureCount(models))
        var textures = [TextureResource?](repeating: nil, count: textureCount)
        var masks = [TextureResource?](repeating: nil, count: textureCount) // cut-outs: RealityKit reads an opacity texture
        for i in 0..<textureCount {
            var width: UInt32 = 0, height: UInt32 = 0
            if let pixels = openbf42ReplayModelsTexture(models, Int32(i), &width, &height), width > 0, height > 0 {
                textures[i] = try? await ReplayTable.texture(pixels, width: Int(width), height: Int(height), alpha: false)
            }
            if let mask = openbf42ReplayModelsTextureMask(models, Int32(i), &width, &height), width > 0, height > 0 {
                masks[i] = try? await ReplayTable.texture(mask, width: Int(width), height: Int(height), alpha: false)
            }
        }

        // One material per texture and material state, shared by every model that uses it.
        var materials: [MaterialKey: PhysicallyBasedMaterial] = [:]
        func materialFor(_ info: OBRBatchInfo) -> PhysicallyBasedMaterial {
            let key = MaterialKey(texture: info.texture, alphaTest: info.alphaTest != 0, alphaRef: info.alphaRef,
                                  twoSided: info.twoSided != 0, transparent: info.transparent != 0)
            if let known = materials[key] { return known }
            var material = PhysicallyBasedMaterial()
            let index = Int(info.texture)
            if index >= 0, index < textures.count, let texture = textures[index] {
                material.baseColor = .init(tint: .white, texture: ReplayTable.repeating(texture))
                // A vehicle part's alpha is usually a reflection mask with a test reference of 0, which cuts nothing:
                // only a real cut-out (a reference above 0) or a transparent part reads the mask.
                let cuts = info.alphaTest != 0 && info.alphaRef > 0
                if let mask = masks[index], cuts || info.transparent != 0 {
                    material.blending = .transparent(opacity: .init(texture: ReplayTable.repeating(mask)))
                    if cuts { material.opacityThreshold = info.alphaRef } // a hard cut: grilles, foliage
                }
            } else {
                material.baseColor = .init(tint: UIColor(white: 0.6, alpha: 1))
            }
            material.roughness = 1.0
            material.metallic = 0.0
            if info.twoSided != 0 { material.faceCulling = .none }
            materials[key] = material
            return material
        }

        let count = Int(openbf42ReplayModelsCount(models))
        var prototypes = [Entity?]()
        prototypes.reserveCapacity(count)
        var built = 0, triangles = 0, parts = 0, skinned = 0
        for m in 0..<count {
            // A soldier (0.22.7): one mesh skinned to his joints.
            let jointCount = Int(openbf42ReplayModelJointCount(models, Int32(m)))
            if jointCount > 0 {
                var looks = [PhysicallyBasedMaterial]()
                var batches = [OBRBatchInfo]()
                var info = OBRModelGroup()
                openbf42ReplayModelGroupInfo(models, Int32(m), 0, &info)
                for b in 0..<Int(info.batchCount) {
                    var batch = OBRBatchInfo()
                    openbf42ReplayModelGroupBatchInfo(models, Int32(m), 0, Int32(b), &batch)
                    batches.append(batch)
                    looks.append(materialFor(batch))
                }
                if let soldier = await soldierEntity(models, model: m, joints: jointCount, batches: batches, looks: looks) {
                    soldier.entity.name = "model \(m)"
                    prototypes.append(soldier.entity)
                    built += 1
                    triangles += soldier.triangles
                    if soldier.skinned { skinned += 1 }
                } else {
                    prototypes.append(nil)
                }
                await Task.yield()
                continue
            }
            let groupCount = Int(openbf42ReplayModelGroupCount(models, Int32(m)))
            var entities = [Entity]()
            var drawn = false
            for g in 0..<groupCount {
                var info = OBRModelGroup()
                openbf42ReplayModelGroupInfo(models, Int32(m), Int32(g), &info)
                // Every batch of a group is a part of one mesh with its own material.
                var descriptors = [MeshDescriptor]()
                var looks = [PhysicallyBasedMaterial]()
                for b in 0..<Int(info.batchCount) {
                    var batch = OBRBatchInfo()
                    openbf42ReplayModelGroupBatchInfo(models, Int32(m), Int32(g), Int32(b), &batch)
                    let n = Int(batch.vertexCount), indexCount = Int(batch.indexCount)
                    guard n > 0, indexCount >= 3,
                          let p = openbf42ReplayModelGroupBatchPositions(models, Int32(m), Int32(g), Int32(b)),
                          let nm = openbf42ReplayModelGroupBatchNormals(models, Int32(m), Int32(g), Int32(b)),
                          let uv = openbf42ReplayModelGroupBatchUVs(models, Int32(m), Int32(g), Int32(b)),
                          let idx = openbf42ReplayModelGroupBatchIndices(models, Int32(m), Int32(g), Int32(b)) else { continue }
                    var positions = [SIMD3<Float>](), normals = [SIMD3<Float>](), uvs = [SIMD2<Float>]()
                    positions.reserveCapacity(n); normals.reserveCapacity(n); uvs.reserveCapacity(n)
                    for v in 0..<n {
                        positions.append(SIMD3<Float>(p[3 * v], p[3 * v + 1], p[3 * v + 2]))
                        normals.append(SIMD3<Float>(nm[3 * v], nm[3 * v + 1], nm[3 * v + 2]))
                        uvs.append(SIMD2<Float>(uv[2 * v], 1 - uv[2 * v + 1])) // the game's v runs down the image, RealityKit's up
                    }
                    var descriptor = MeshDescriptor(name: "model \(m) group \(g) part \(b)")
                    descriptor.positions = MeshBuffers.Positions(positions)
                    descriptor.normals = MeshBuffers.Normals(normals)
                    descriptor.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
                    descriptor.primitives = .triangles(Array(UnsafeBufferPointer(start: idx, count: indexCount)))
                    descriptor.materials = .allFaces(UInt32(looks.count))
                    descriptors.append(descriptor)
                    looks.append(materialFor(batch))
                    triangles += indexCount / 3
                }
                var entity = Entity()
                if !descriptors.isEmpty, let mesh = try? await MeshResource(from: descriptors) { // made off the main thread
                    entity = ModelEntity(mesh: mesh, materials: looks)
                    drawn = true
                }
                if g == 0 {
                    entity.name = "model \(m)"
                } else {
                    entity.name = ReplayModelAnimator.partName(models, model: m, group: g)
                    entity.position = SIMD3<Float>(info.x, info.y, info.z)
                    entity.orientation = simd_quatf(ix: info.qx, iy: info.qy, iz: info.qz, r: info.qw)
                    // A propeller shows its level for an engine at rest until the animator says otherwise.
                    if info.kind == 3 { entity.isEnabled = info.minRevs < 0 && info.maxRevs >= 0 }
                    let parent = Int(info.parent)
                    (parent >= 0 && parent < entities.count ? entities[parent] : entities[0]).addChild(entity)
                    parts += 1
                }
                entities.append(entity)
            }
            guard drawn, let root = entities.first else {
                prototypes.append(nil)
                continue
            }
            prototypes.append(root)
            built += 1
            await Task.yield() // keeps the spinner turning while the models are made
        }
        replayLog("[replay] models on the table: \(built) of \(count), \(parts) moving parts, \(skinned) skinned soldiers, \(triangles) triangles, \(textureCount) textures")
        return prototypes
    }

    // A soldier's prototype: his batches as the parts of one mesh skinned to his joints (no joint has a parent:
    // each joint's transform is its place in the model). Should RealityKit refuse the skinned mesh, the same
    // vertices posed standing on the CPU, still.
    private static func soldierEntity(_ models: OpaquePointer, model m: Int, joints jointCount: Int,
                                      batches: [OBRBatchInfo], looks: [PhysicallyBasedMaterial]) async -> (entity: ModelEntity, triangles: Int, skinned: Bool)? {
        let skeletonID = "soldier \(m)"
        var joints = [MeshResource.Skeleton.Joint]()
        var standing = [simd_float4x4]() // per joint: from where the vertices were placed to the standing pose
        joints.reserveCapacity(jointCount)
        standing.reserveCapacity(jointCount)
        for j in 0..<jointCount {
            var bind = OBRJointPose(), rest = OBRJointPose()
            openbf42ReplayModelJointInfo(models, Int32(m), Int32(j), &bind, &rest)
            let name = String(cString: openbf42ReplayModelJointName(models, Int32(m), Int32(j)))
            let inverseBind = ReplayModelAnimator.transform(bind).matrix.inverse
            let restPose = ReplayModelAnimator.transform(rest)
            joints.append(MeshResource.Skeleton.Joint(name: name, parentIndex: nil, inverseBindPoseMatrix: inverseBind, restPoseTransform: restPose))
            standing.append(restPose.matrix * inverseBind)
        }
        var parts = [MeshResource.Part]()
        var still = [MeshDescriptor]()
        var triangles = 0
        for (b, batch) in batches.enumerated() {
            let n = Int(batch.vertexCount), indexCount = Int(batch.indexCount)
            guard n > 0, indexCount >= 3,
                  let p = openbf42ReplayModelGroupBatchPositions(models, Int32(m), 0, Int32(b)),
                  let nm = openbf42ReplayModelGroupBatchNormals(models, Int32(m), 0, Int32(b)),
                  let uv = openbf42ReplayModelGroupBatchUVs(models, Int32(m), 0, Int32(b)),
                  let idx = openbf42ReplayModelGroupBatchIndices(models, Int32(m), 0, Int32(b)),
                  let jp = openbf42ReplayModelGroupBatchJoints(models, Int32(m), 0, Int32(b)),
                  let wp = openbf42ReplayModelGroupBatchWeights(models, Int32(m), 0, Int32(b)) else { continue }
            var positions = [SIMD3<Float>](), normals = [SIMD3<Float>](), uvs = [SIMD2<Float>]()
            var influences = [MeshJointInfluence]()
            var posedPositions = [SIMD3<Float>](), posedNormals = [SIMD3<Float>]()
            positions.reserveCapacity(n); normals.reserveCapacity(n); uvs.reserveCapacity(n); influences.reserveCapacity(n * 4)
            posedPositions.reserveCapacity(n); posedNormals.reserveCapacity(n)
            for v in 0..<n {
                let position = SIMD3<Float>(p[3 * v], p[3 * v + 1], p[3 * v + 2])
                let normal = SIMD3<Float>(nm[3 * v], nm[3 * v + 1], nm[3 * v + 2])
                positions.append(position)
                normals.append(normal)
                uvs.append(SIMD2<Float>(uv[2 * v], 1 - uv[2 * v + 1])) // the game's v runs down the image, RealityKit's up
                var at = SIMD4<Float>(0, 0, 0, 0), facing = SIMD4<Float>(0, 0, 0, 0)
                for k in 0..<4 {
                    let joint = min(Int(jp[4 * v + k]), jointCount - 1), weight = wp[4 * v + k]
                    influences.append(MeshJointInfluence(jointIndex: joint, weight: weight))
                    at += weight * (standing[joint] * SIMD4<Float>(position, 1))
                    facing += weight * (standing[joint] * SIMD4<Float>(normal, 0))
                }
                posedPositions.append(SIMD3<Float>(at.x, at.y, at.z))
                let length = simd_length(SIMD3<Float>(facing.x, facing.y, facing.z))
                posedNormals.append(length > 1e-6 ? SIMD3<Float>(facing.x, facing.y, facing.z) / length : normal)
            }
            let indices = Array(UnsafeBufferPointer(start: idx, count: indexCount))
            var part = MeshResource.Part(id: "soldier \(m) part \(b)", materialIndex: b)
            part.positions = MeshBuffers.Positions(positions)
            part.normals = MeshBuffers.Normals(normals)
            part.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
            part.triangleIndices = MeshBuffers.TriangleIndices(indices)
            part.jointInfluences = MeshResource.JointInfluences(influences: MeshBuffers.JointInfluences(influences), influencesPerVertex: 4)
            part.skeletonID = skeletonID
            parts.append(part)
            var descriptor = MeshDescriptor(name: "soldier \(m) part \(b)")
            descriptor.positions = MeshBuffers.Positions(posedPositions)
            descriptor.normals = MeshBuffers.Normals(posedNormals)
            descriptor.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
            descriptor.primitives = .triangles(indices)
            descriptor.materials = .allFaces(UInt32(b))
            still.append(descriptor)
            triangles += indexCount / 3
        }
        guard !parts.isEmpty else { return nil }
        var contents = MeshResource.Contents()
        contents.skeletons = MeshSkeletonCollection([MeshResource.Skeleton(id: skeletonID, joints: joints)])
        contents.models = MeshModelCollection([MeshResource.Model(id: "soldier \(m) model", parts: parts)])
        contents.instances = MeshInstanceCollection([MeshResource.Instance(id: "soldier \(m) instance", model: "soldier \(m) model")])
        do {
            let mesh = try await MeshResource(from: contents) // made off the main thread
            return (ModelEntity(mesh: mesh, materials: looks), triangles, true)
        } catch {
            replayLog("[replay] soldier model \(m): the skinned mesh was refused (\(error)); he stands still")
        }
        guard let mesh = try? await MeshResource(from: still) else { return nil }
        return (ModelEntity(mesh: mesh, materials: looks), triangles, false)
    }

    private struct MaterialKey: Hashable {
        let texture: Int32
        let alphaTest: Bool
        let alphaRef: Float
        let twoSided: Bool
        let transparent: Bool
    }
}

// Poses the moving parts of a marker's model clone (0.22.7): the recorded rotations of turrets, guns and mounts
// (the server recorder's `j`), wheels rolled by the object's speed, propellers turned by the engine's revs or its
// speed, each propeller's level for the revs shown. The bridge does the work (openbf42ReplayModelPose); here
// each group's entity is found by its place in the clone, the same as in the prototype.
@MainActor final class ReplayModelAnimator {
    private let replay: OpaquePointer
    private let models: OpaquePointer
    private let paths: [[[Int]]]    // per model, per group: child indices from the clone's root ([] for one that never moves)
    private let names: [[String]]   // per model, per group: the entity's name, to check the path found it
    private var poses: [OBRGroupPose]
    // Soldiers (0.22.7): per model its joint count (0: not a skinned soldier); the bridge's joints each frame;
    // per model, for each of the entity's joints (as RealityKit lists them) the bridge's joint; and per model
    // the transforms handed to the entity, kept so a frame allocates nothing new.
    private let jointCounts: [Int]
    private var jointPoses: [OBRJointPose]
    private var jointOrder: [Int: [Int]] = [:]
    private var jointTransforms: [Int: [Transform]] = [:]
    private var unlisted = Set<Int>() // soldier models whose entity listed no joints (logged once)

    // models must stay alive while it is used (openbf42ReplayModelsReleaseGeometry may have freed its geometry).
    init(replay: OpaquePointer, models: OpaquePointer) {
        self.replay = replay
        self.models = models
        let modelCount = Int(openbf42ReplayModelsCount(models))
        let counts = (0..<modelCount).map { Int(openbf42ReplayModelJointCount(models, Int32($0))) }
        jointCounts = counts
        jointPoses = [OBRJointPose](repeating: OBRJointPose(), count: max(1, counts.max() ?? 0))
        var allPaths = [[[Int]]](), allNames = [[String]]()
        var most = 1
        for m in 0..<modelCount {
            let count = Int(openbf42ReplayModelGroupCount(models, Int32(m)))
            most = max(most, count)
            guard count > 1 else { allPaths.append([]); allNames.append([]); continue }
            var paths = [[Int]](repeating: [], count: count)
            var names = [String](repeating: "", count: count)
            var children = [Int](repeating: 0, count: count) // each group's group children so far, in the prototype's order
            for g in 1..<count {
                var info = OBRModelGroup()
                openbf42ReplayModelGroupInfo(models, Int32(m), Int32(g), &info)
                let parent = Int(info.parent) >= 0 && Int(info.parent) < g ? Int(info.parent) : 0
                paths[g] = paths[parent] + [children[parent]]
                children[parent] += 1
                names[g] = ReplayModelAnimator.partName(models, model: m, group: g)
            }
            allPaths.append(paths)
            allNames.append(names)
        }
        paths = allPaths
        names = allNames
        poses = [OBRGroupPose](repeating: OBRGroupPose(), count: most)
    }

    nonisolated static func partName(_ models: OpaquePointer, model: Int, group: Int) -> String {
        "part:\(String(cString: openbf42ReplayModelGroupName(models, Int32(model), Int32(group)))):\(group)"
    }

    // A joint as the bridge gives it (its place in the model, its rotation, its size).
    static func transform(_ p: OBRJointPose) -> Transform {
        Transform(scale: SIMD3<Float>(repeating: p.scale), rotation: simd_quatf(ix: p.qx, iy: p.qy, iz: p.qz, r: p.qw),
                  translation: SIMD3<Float>(p.x, p.y, p.z))
    }

    // Poses a marker's model clone at t: recorded part rotations (j), wheels from the object's speed
    // (openbf42ReplayObjectVelocity), propellers from revs or speed. Cheap; called every frame per visible vehicle.
    // 0.22.7: a soldier's skeleton (object: his body), as the recording's states and the engine's clips say.
    func pose(_ dressed: Entity, model: Int, object: UInt32, t: Double) {
        if model >= 0, model < jointCounts.count, jointCounts[model] > 0 {
            poseSoldier(dressed, model: model, object: object, t: t)
            return
        }
        guard model >= 0, model < paths.count, paths[model].count > 1 else { return } // nothing on it moves
        let written = Int(poses.withUnsafeMutableBufferPointer {
            openbf42ReplayModelPose(models, replay, Int32(model), object, t, $0.baseAddress, Int32($0.count))
        })
        let count = min(written, paths[model].count)
        guard count > 1 else { return }
        for g in 1..<count {
            guard let part = entity(in: dressed, model: model, group: g) else { continue }
            let p = poses[g]
            part.orientation = simd_quatf(ix: p.qx, iy: p.qy, iz: p.qz, r: p.qw)
            let shown = p.visible != 0
            if part.isEnabled != shown { part.isEnabled = shown }
        }
    }

    // A soldier clone (the skinned ModelEntity itself): the bridge's joints for t, onto the entity's joints. The
    // entity lists its joints by name ("j<index>", perhaps behind a path); matched once per model.
    private func poseSoldier(_ dressed: Entity, model: Int, object: UInt32, t: Double) {
        guard let skinned = dressed as? ModelEntity else { return }
        let order: [Int]
        if let known = jointOrder[model] {
            order = known
        } else {
            let entityJoints = skinned.jointNames
            guard !entityJoints.isEmpty else { // a mesh that is not skinned (refused), or joints not listed yet
                if unlisted.insert(model).inserted { replayLog("[replay] soldier model \(model): the entity lists no joints; he stands still") }
                return
            }
            var index = [String: Int]()
            for j in 0..<jointCounts[model] { index[String(cString: openbf42ReplayModelJointName(models, Int32(model), Int32(j)))] = j }
            order = entityJoints.map { name in index[name] ?? index[String(name.split(separator: "/").last ?? "")] ?? -1 }
            jointOrder[model] = order
            let missing = order.filter { $0 < 0 }.count
            if missing > 0 {
                replayLog("[replay] soldier model \(model): \(entityJoints.count) joints on the entity, \(missing) unknown; those stay at rest")
            }
        }
        guard !order.isEmpty else { return }
        let written = Int(jointPoses.withUnsafeMutableBufferPointer {
            openbf42ReplaySoldierPose(models, replay, Int32(model), object, t, $0.baseAddress, Int32($0.count))
        })
        guard written > 0 else { return }
        var transforms = jointTransforms[model] ?? skinned.jointTransforms
        jointTransforms[model] = nil // uniquely held while it is filled
        if transforms.count != order.count { transforms = [Transform](repeating: .identity, count: order.count) }
        for k in 0..<order.count {
            let j = order[k]
            if j >= 0 && j < written { transforms[k] = ReplayModelAnimator.transform(jointPoses[j]) }
        }
        skinned.jointTransforms = transforms
        jointTransforms[model] = transforms
    }

    private func entity(in root: Entity, model: Int, group: Int) -> Entity? {
        var at = root
        for index in paths[model][group] {
            let children = at.children
            guard index < children.count else { return root.findEntity(named: names[model][group]) }
            at = children[children.index(children.startIndex, offsetBy: index)]
        }
        return at.name == names[model][group] ? at : root.findEntity(named: names[model][group])
    }
}
