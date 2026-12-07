// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.6): the soldiers' and vehicles' own models on the table. The bridge (replay_models.mm)
// builds each model the recording needs from the game files on the headset, at true scale and already in the
// table's handedness; here each becomes one prototype entity that the markers clone and pose.
// 0.22.7: a prototype is a tree, one child entity per moving part ("part:<template>:<group>": turrets, guns,
// wheels, propeller levels) hanging from the part it rides on; ReplayModelAnimator turns them each frame.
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
        var built = 0, triangles = 0, parts = 0
        for m in 0..<count {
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
        replayLog("[replay] models on the table: \(built) of \(count), \(parts) moving parts, \(triangles) triangles, \(textureCount) textures")
        return prototypes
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

    // models must stay alive while it is used (openbf42ReplayModelsReleaseGeometry may have freed its geometry).
    init(replay: OpaquePointer, models: OpaquePointer) {
        self.replay = replay
        self.models = models
        var allPaths = [[[Int]]](), allNames = [[String]]()
        var most = 1
        for m in 0..<Int(openbf42ReplayModelsCount(models)) {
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

    // Poses a marker's model clone at t: recorded part rotations (j), wheels from the object's speed
    // (openbf42ReplayObjectVelocity), propellers from revs or speed. Cheap; called every frame per visible vehicle.
    func pose(_ dressed: Entity, model: Int, object: UInt32, t: Double) {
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
