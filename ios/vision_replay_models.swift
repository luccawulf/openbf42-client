// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.6): the soldiers' and vehicles' own models on the table. The bridge (replay_models.mm)
// builds each model the recording needs from the game files on the headset, at true scale and already in the
// table's handedness; here each becomes one prototype entity that the markers clone and pose.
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
        var built = 0, triangles = 0
        for m in 0..<count {
            // Every batch of a model is a part of one mesh with its own material: one entity to clone per marker.
            var descriptors = [MeshDescriptor]()
            var parts = [PhysicallyBasedMaterial]()
            for b in 0..<Int(openbf42ReplayModelBatchCount(models, Int32(m))) {
                var info = OBRBatchInfo()
                openbf42ReplayModelBatchInfo(models, Int32(m), Int32(b), &info)
                let n = Int(info.vertexCount), indexCount = Int(info.indexCount)
                guard n > 0, indexCount >= 3,
                      let p = openbf42ReplayModelBatchPositions(models, Int32(m), Int32(b)),
                      let nm = openbf42ReplayModelBatchNormals(models, Int32(m), Int32(b)),
                      let uv = openbf42ReplayModelBatchUVs(models, Int32(m), Int32(b)),
                      let idx = openbf42ReplayModelBatchIndices(models, Int32(m), Int32(b)) else { continue }
                var positions = [SIMD3<Float>](), normals = [SIMD3<Float>](), uvs = [SIMD2<Float>]()
                positions.reserveCapacity(n); normals.reserveCapacity(n); uvs.reserveCapacity(n)
                for v in 0..<n {
                    positions.append(SIMD3<Float>(p[3 * v], p[3 * v + 1], p[3 * v + 2]))
                    normals.append(SIMD3<Float>(nm[3 * v], nm[3 * v + 1], nm[3 * v + 2]))
                    uvs.append(SIMD2<Float>(uv[2 * v], 1 - uv[2 * v + 1])) // the game's v runs down the image, RealityKit's up
                }
                var descriptor = MeshDescriptor(name: "model \(m) part \(b)")
                descriptor.positions = MeshBuffers.Positions(positions)
                descriptor.normals = MeshBuffers.Normals(normals)
                descriptor.textureCoordinates = MeshBuffers.TextureCoordinates(uvs)
                descriptor.primitives = .triangles(Array(UnsafeBufferPointer(start: idx, count: indexCount)))
                descriptor.materials = .allFaces(UInt32(parts.count))
                descriptors.append(descriptor)
                parts.append(materialFor(info))
                triangles += indexCount / 3
            }
            guard !descriptors.isEmpty, let mesh = try? await MeshResource(from: descriptors) else { // made off the main thread
                prototypes.append(nil)
                continue
            }
            let entity = ModelEntity(mesh: mesh, materials: parts)
            entity.name = "model \(m)"
            prototypes.append(entity)
            built += 1
            await Task.yield() // keeps the spinner turning while the models are made
        }
        replayLog("[replay] models on the table: \(built) of \(count), \(triangles) triangles, \(textureCount) textures")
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
