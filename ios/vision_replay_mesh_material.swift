// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.8): the game's own lighting for the soldiers' and vehicles' models, and its fog, as a
// RealityKit shader-graph material made at run time from USDA text (nothing to bundle), as the buildings' is
// (vision_replay_material.swift).
//
// 0.22.7 drew every model part with a PhysicallyBasedMaterial lit by the room, far too dark. The game lights a
// StandardMesh part by its vertex: clamp(globalAmbient + ambient + materialDiffuse x diffuse x max(0, N.L)),
// L towards the sun (environment.hpp StandardMeshLighting, the level's init.con), and its texture stage doubles
// that (MODULATE2X: viewer.mm litTransparentFragment and environmentColor's lit path). This material is unlit and
// does the same per pixel, with the normal in the room's coordinates and the sun turned with the table:
//   light = clamp(Ambient + Diffuse x max(0, dot(normalize(N), Sun)), 0, 1)   (the game's units, gamma space)
//   colour = clamp(texture x light^2.2 x LightScale, 0, 1)                    (LightScale 2^2.2: x2 in linear light)
// A part its shader leaves unlit (`lighting false`: a propeller's blur) is its texture as it is (Ambient 0.5,
// Diffuse 0). Soldiers take the level's animatedMeshAmbientColor as their ambient. Three variants: solid, cut
// (texture alpha against OpacityThreshold: grilles, foliage) and blended (texture alpha as opacity: glass, the
// propeller's blurred disc, whose shape is only in its alpha). Fog as the buildings' (the same inputs).
//
// Every model part's material is one of a shared few (by texture and state); each model entity carries
// ReplayModelLook naming them, which clones keep. When the sun turns or the fog moves, the shared ones change
// once and each live entity's are put back (a scene query): ReplayTable calls follow(_:) from applyView and
// setFog(...) from updateFog. If the material cannot be made on the headset, the models fall back to a plain
// unlit texture and the log says why ([replay] lines).
import Foundation
import RealityKit
import UIKit

// Which of ReplayMeshLighting's shared materials a model entity wears, slot by slot (a clone keeps it).
struct ReplayModelLook: Component {
    var materials: [Int]
}

@MainActor
final class ReplayMeshLighting {
    static let shared = ReplayMeshLighting()

    enum Variant { case solid, cut, blended }
    struct Templates { let solid: ShaderGraphMaterial; let cut: ShaderGraphMaterial; let blended: ShaderGraphMaterial }
    private var templates: Templates?
    private var failed = false
    private var registered = false

    // 2^2.2: the game doubles its lit colour in gamma space (MODULATE2X); in linear light that is this factor.
    static let lightScale: Float = 4.5948

    func load() async -> Templates? {
        if !registered { ReplayModelLook.registerComponent(); registered = true }
        if let templates { return templates }
        if failed { return nil }
        do {
            let data = Data(ReplayMeshLighting.usda.utf8)
            let made = Templates(solid: try await ShaderGraphMaterial(named: "/Root/Solid", from: data),
                                 cut: try await ShaderGraphMaterial(named: "/Root/Cut", from: data),
                                 blended: try await ShaderGraphMaterial(named: "/Root/Blended", from: data))
            templates = made
            replayLog("[replay] the models' lighting material is ready")
            return made
        } catch {
            failed = true
            replayLog("[replay] the models' lighting material did not load, plain textures instead: \(error)")
            return nil
        }
    }

    // MARK: The level's light

    // The sun in the table's frame (towards it), and the level's colours in the game's units (bridge: replay_models.h).
    private(set) var tableSun = SIMD3<Float>(0, 0.707, -0.707)
    private var ambient = SIMD3<Float>(repeating: 1), diffuse = SIMD3<Float>(repeating: 1), soldierAmbient = SIMD3<Float>(repeating: 1)

    // The models whose build owns the shared materials (0.22.8): an older build still running stops adding to them.
    private(set) var owner: OpaquePointer?

    // A new recording's models: its level's light, and no shared materials yet.
    func begin(_ models: OpaquePointer) {
        var light = OBRModelLighting()
        openbf42ReplayModelsLighting(models, &light)
        let sun = SIMD3<Float>(light.sunX, light.sunY, light.sunZ)
        tableSun = simd_length(sun) > 1e-4 ? simd_normalize(sun) : SIMD3<Float>(0, 0.707, -0.707)
        ambient = SIMD3(light.ambientR, light.ambientG, light.ambientB)
        diffuse = SIMD3(light.diffuseR, light.diffuseG, light.diffuseB)
        soldierAmbient = SIMD3(light.soldierAmbientR, light.soldierAmbientG, light.soldierAmbientB)
        reset()
        owner = models
        roomSun = tableSun // the table starts unturned: its frame is the room's, turned only about y
    }

    // Lets go of the shared materials and the prototypes (a closed recording).
    func reset() {
        owner = nil
        dirty = false; lastRefresh = -1
        eyeMaterials = []; eyeCopies = []
        materials = []
        keys = [:]
        prototypes = []
    }

    // MARK: The shared materials

    struct Key: Hashable {
        let texture: Int32
        let variant: Int
        let alphaRef: Float
        let twoSided: Bool
        let depthWrite: Bool
        let lit: Bool
        let diffuse: SIMD3<Float>
        let soldier: Bool
    }
    private var materials: [ShaderGraphMaterial] = []
    private var keys: [Key: Int] = [:]

    // The shared material for a part (its index), made once: its texture (with its alpha for cut and blended),
    // how its shader lights it and whether it is a soldier's. nil when the material did not load.
    func material(_ templates: Templates, key: Key, variant: Variant, texture: MaterialParameters.Texture?) -> Int? {
        if let known = keys[key] { return known }
        var material: ShaderGraphMaterial
        switch variant {
        case .solid: material = templates.solid
        case .cut: material = templates.cut
        case .blended: material = templates.blended
        }
        if let texture { try? material.setParameter(name: "Texture", value: .texture(texture)) }
        if variant == .cut { try? material.setParameter(name: "OpacityThreshold", value: .float(key.alphaRef)) }
        // The game's light for this part: unlit is its texture (0.5 doubled), lit the level's colours.
        let lit = key.lit
        try? material.setParameter(name: "Ambient", value: .simd3Float(lit ? (key.soldier ? soldierAmbient : ambient) : SIMD3(repeating: 0.5)))
        try? material.setParameter(name: "Diffuse", value: .simd3Float(lit ? diffuse * key.diffuse : .zero))
        try? material.setParameter(name: "LightScale", value: .float(ReplayMeshLighting.lightScale))
        if key.twoSided { material.faceCulling = .none }
        if !key.depthWrite { material.writesDepth = false } // a propeller's blur, as its shader says
        apply(&material)
        materials.append(material)
        keys[key] = materials.count - 1
        return materials.count - 1
    }

    func sharedMaterial(_ index: Int) -> ShaderGraphMaterial { materials[index] }

    // A prototype's model entity and the shared materials it wears (a clone keeps them, ReplayModelLook).
    func register(_ entity: Entity, materials indices: [Int]) {
        entity.components.set(ReplayModelLook(materials: indices))
        prototypes.append(WeakEntity(entity))
    }

    // MARK: The sun and the fog

    private var roomSun: SIMD3<Float>?
    private struct Fog: Equatable {
        var amount: Float = 0, centre = SIMD3<Float>(0, 0, 0), metresPerUnit: Float = 1, start: Float = 75, end: Float = 500
        var colour = SIMD3<Float>(1, 1, 1)
    }
    private var fog = Fog()
    private final class WeakEntity { weak var entity: Entity?; init(_ entity: Entity) { self.entity = entity } }
    private var prototypes: [WeakEntity] = []

    // From ReplayTable.applyView: the sun turns with the map (`world`, the table's map entity). Cheap when the
    // table has not turned; under 2 degrees of turn changes nothing.
    func follow(_ world: Entity) {
        setSun(room: world.convert(direction: tableSun, to: nil), in: world)
    }

    // The sun in RealityKit's world (room) coordinates, towards it. `world`: any entity in the table's scene.
    func setSun(room: SIMD3<Float>, in world: Entity) {
        let length = simd_length(room)
        guard length > 1e-6, length.isFinite else { return }
        let sun = room / length
        if let roomSun, simd_dot(roomSun, sun) > 0.99939 { return } // within 2 degrees
        roomSun = sun
        dirty = true
    }

    // From ReplayTable.updateFog, with the buildings' values: amount 0 turns it off. Cheap when nothing changed.
    func setFog(amount: Float, centre: SIMD3<Float>, metresPerUnit: Float, start: Float, end: Float, colour: SIMD3<Float>, in world: Entity) {
        let next = Fog(amount: amount, centre: centre, metresPerUnit: metresPerUnit, start: start, end: max(end, start + 1), colour: colour)
        guard next != fog else { return }
        let off = next.amount == 0 && fog.amount == 0 // the fog stays off: where it would be does not matter
        fog = next
        if !off { dirty = true }
    }

    // From ReplayTable.updateFog, every frame (0.22.8): a refresh redoes every model's materials, so while the table
    // turns or the fog's centre moves it happens at most four times a second, and once more when it settles.
    private var dirty = false
    private var lastRefresh: Double = -1
    func flush(now: Double, in world: Entity) {
        guard dirty, lastRefresh < 0 || now < lastRefresh || now - lastRefresh >= 0.25 else { return }
        dirty = false
        lastRefresh = now
        refresh(in: world)
    }

    // The sun and the fog onto a shared material.
    private func apply(_ material: inout ShaderGraphMaterial) {
        try? material.setParameter(name: "Sun", value: .simd3Float(roomSun ?? tableSun))
        try? material.setParameter(name: "FogAmount", value: .float(fog.amount))
        try? material.setParameter(name: "FogCenter", value: .simd3Float(fog.centre))
        try? material.setParameter(name: "MetresPerUnit", value: .float(fog.metresPerUnit))
        try? material.setParameter(name: "FogStart", value: .float(fog.start))
        try? material.setParameter(name: "FogEnd", value: .float(fog.end))
        try? material.setParameter(name: "FogColor", value: .simd3Float(fog.colour))
    }

    // The shared materials changed once, then every model entity wearing them takes them again: the prototypes
    // (outside the scene, for the next clones) and the live clones in the table's scene.
    private func refresh(in world: Entity?) {
        guard !materials.isEmpty else { return }
        for i in materials.indices { apply(&materials[i]) }
        prototypes.removeAll { $0.entity == nil }
        for weak in prototypes { if let entity = weak.entity { wear(entity) } }
        if let scene = world?.scene {
            for entity in scene.performQuery(EntityQuery(where: .has(ReplayModelLook.self))) { wear(entity) }
        }
    }

    private func wear(_ entity: Entity) {
        guard let look = entity.components[ReplayModelLook.self], var model = entity.components[ModelComponent.self],
              look.materials.count == model.materials.count else { return }
        var looks = [any RealityKit.Material]()
        looks.reserveCapacity(look.materials.count)
        for index in look.materials {
            guard index >= 0, index < materials.count else { return }
            looks.append(materials[index])
        }
        model.materials = looks
        entity.components.set(model)
    }

    // A copy drawn elsewhere (the first-person window's world, unturned, in map metres): its model entities wear the
    // eye's own set of the shared materials, under the sun in the table's frame (tableSun) and the eye's fog (0.22.8:
    // setEyeFog), so its vehicles and soldiers fog as its buildings do.
    private var eyeSun = SIMD3<Float>(0, 0.707, -0.707)
    private var eyeFog = Fog()
    private var eyeMaterials: [ShaderGraphMaterial] = []
    private var eyeCopies: [WeakEntity] = []

    func relight(_ entity: Entity, sun: SIMD3<Float>) {
        if sun != eyeSun || eyeMaterials.count != materials.count { eyeSun = sun; makeEyeMaterials() }
        wearEye(entity, keep: true)
    }

    // From the first-person window's fog update: amount 0 turns it off; centre is the eye, in map metres.
    func setEyeFog(amount: Float, centre: SIMD3<Float>, start: Float, end: Float, colour: SIMD3<Float>) {
        let next = Fog(amount: amount, centre: centre, metresPerUnit: 1, start: start, end: max(end, start + 1), colour: colour)
        guard next != eyeFog else { return }
        eyeFog = next
        makeEyeMaterials()
        eyeCopies.removeAll { $0.entity == nil }
        for weak in eyeCopies { if let entity = weak.entity { wearEye(entity, keep: false) } }
    }

    private func makeEyeMaterials() {
        eyeMaterials = materials.map { shared in
            var material = shared
            try? material.setParameter(name: "Sun", value: .simd3Float(eyeSun))
            try? material.setParameter(name: "FogAmount", value: .float(eyeFog.amount))
            try? material.setParameter(name: "FogCenter", value: .simd3Float(eyeFog.centre))
            try? material.setParameter(name: "MetresPerUnit", value: .float(1))
            try? material.setParameter(name: "FogStart", value: .float(eyeFog.start))
            try? material.setParameter(name: "FogEnd", value: .float(eyeFog.end))
            try? material.setParameter(name: "FogColor", value: .simd3Float(eyeFog.colour))
            return material
        }
    }

    private func wearEye(_ entity: Entity, keep: Bool) {
        if let look = entity.components[ReplayModelLook.self], var model = entity.components[ModelComponent.self],
           look.materials.count == model.materials.count, look.materials.allSatisfy({ $0 >= 0 && $0 < eyeMaterials.count }) {
            model.materials = look.materials.map { index -> any RealityKit.Material in eyeMaterials[index] }
            entity.components.set(model)
            if keep { eyeCopies.append(WeakEntity(entity)) }
        }
        for child in entity.children { wearEye(child, keep: keep) }
    }

    // MARK: The USDA

    static let usda: String = """
    #usda 1.0
    (
        defaultPrim = "Root"
        metersPerUnit = 1
        upAxis = "Y"
    )
    def Xform "Root"
    {
    \(material("Solid", opacity: .opaque))
    \(material("Cut", opacity: .cut))
    \(material("Blended", opacity: .blend))
    }
    """

    private enum Opacity { case opaque, cut, blend }

    // `opacity`: a solid material never connects opacity, so RealityKit keeps it in the opaque pass; a cut one
    // reads the texture's alpha against OpacityThreshold; a blended one takes the texture's alpha as its opacity.
    private static func material(_ name: String, opacity: Opacity) -> String {
        let p = "/Root/\(name)"
        let opacityLines: String
        switch opacity {
        case .opaque: opacityLines = ""
        case .cut: opacityLines = """
                float inputs:opacity.connect = <\(p)/Ch.outputs:outa>
                float inputs:opacityThreshold.connect = <\(p).inputs:OpacityThreshold>
        """
        case .blend: opacityLines = """
                float inputs:opacity.connect = <\(p)/Ch.outputs:outa>
        """
        }
        return """
        def Material "\(name)"
        {
            asset inputs:Texture
            float3 inputs:Sun = (0, 0.707, -0.707)
            float3 inputs:Ambient = (0.33, 0.33, 0.33)
            float3 inputs:Diffuse = (0.5, 0.5, 0.5)
            float inputs:LightScale = 4.5948
            float inputs:OpacityThreshold = 0.5
            float3 inputs:FogCenter = (0, 0, 0)
            float inputs:MetresPerUnit = 1
            float inputs:FogStart = 75
            float inputs:FogEnd = 500
            float3 inputs:FogColor = (1, 1, 1)
            float inputs:FogAmount = 0
            token outputs:mtlx:surface.connect = <\(p)/Surface.outputs:out>
            token outputs:realitykit:vertex

            def Shader "Surface"
            {
                uniform token info:id = "ND_realitykit_unlit_surfaceshader"
                color3f inputs:color.connect = <\(p)/Fogged.outputs:out>
        \(opacityLines)
                token outputs:out
            }
            def Shader "UV0"
            {
                uniform token info:id = "ND_texcoord_vector2"
                int inputs:index = 0
                float2 outputs:out
            }
            def Shader "Albedo"
            {
                uniform token info:id = "ND_image_color4"
                asset inputs:file.connect = <\(p).inputs:Texture>
                float2 inputs:texcoord.connect = <\(p)/UV0.outputs:out>
                string inputs:uaddressmode = "periodic"
                string inputs:vaddressmode = "periodic"
                color4f inputs:default = (0.6, 0.6, 0.6, 1)
                color4f outputs:out
            }
            def Shader "Ch"
            {
                uniform token info:id = "ND_separate4_color4"
                color4f inputs:in.connect = <\(p)/Albedo.outputs:out>
                float outputs:outr
                float outputs:outg
                float outputs:outb
                float outputs:outa
            }
            def Shader "RGB"
            {
                uniform token info:id = "ND_combine3_color3"
                float inputs:in1.connect = <\(p)/Ch.outputs:outr>
                float inputs:in2.connect = <\(p)/Ch.outputs:outg>
                float inputs:in3.connect = <\(p)/Ch.outputs:outb>
                color3f outputs:out
            }
            def Shader "Normal"
            {
                uniform token info:id = "ND_normal_vector3"
                string inputs:space = "world"
                float3 outputs:out
            }
            def Shader "N"
            {
                uniform token info:id = "ND_normalize_vector3"
                float3 inputs:in.connect = <\(p)/Normal.outputs:out>
                float3 outputs:out
            }
            def Shader "NdotL"
            {
                uniform token info:id = "ND_dotproduct_vector3"
                float3 inputs:in1.connect = <\(p)/N.outputs:out>
                float3 inputs:in2.connect = <\(p).inputs:Sun>
                float outputs:out
            }
            def Shader "Lambert"
            {
                uniform token info:id = "ND_max_float"
                float inputs:in1.connect = <\(p)/NdotL.outputs:out>
                float inputs:in2 = 0
                float outputs:out
            }
            def Shader "Sunlit"
            {
                uniform token info:id = "ND_multiply_vector3FA"
                float3 inputs:in1.connect = <\(p).inputs:Diffuse>
                float inputs:in2.connect = <\(p)/Lambert.outputs:out>
                float3 outputs:out
            }
            def Shader "Vertex"
            {
                uniform token info:id = "ND_add_vector3"
                float3 inputs:in1.connect = <\(p).inputs:Ambient>
                float3 inputs:in2.connect = <\(p)/Sunlit.outputs:out>
                float3 outputs:out
            }
            def Shader "Clamped"
            {
                uniform token info:id = "ND_clamp_vector3FA"
                float3 inputs:in.connect = <\(p)/Vertex.outputs:out>
                float inputs:low = 0
                float inputs:high = 1
                float3 outputs:out
            }
            def Shader "Linear"
            {
                uniform token info:id = "ND_power_vector3FA"
                float3 inputs:in1.connect = <\(p)/Clamped.outputs:out>
                float inputs:in2 = 2.2
                float3 outputs:out
            }
            def Shader "Doubled"
            {
                uniform token info:id = "ND_multiply_vector3FA"
                float3 inputs:in1.connect = <\(p)/Linear.outputs:out>
                float inputs:in2.connect = <\(p).inputs:LightScale>
                float3 outputs:out
            }
            def Shader "Light"
            {
                uniform token info:id = "ND_convert_vector3_color3"
                float3 inputs:in.connect = <\(p)/Doubled.outputs:out>
                color3f outputs:out
            }
            def Shader "Lit"
            {
                uniform token info:id = "ND_multiply_color3"
                color3f inputs:in1.connect = <\(p)/RGB.outputs:out>
                color3f inputs:in2.connect = <\(p)/Light.outputs:out>
                color3f outputs:out
            }
            def Shader "Sat"
            {
                uniform token info:id = "ND_clamp_color3FA"
                color3f inputs:in.connect = <\(p)/Lit.outputs:out>
                float inputs:low = 0
                float inputs:high = 1
                color3f outputs:out
            }
            def Shader "World"
            {
                uniform token info:id = "ND_position_vector3"
                string inputs:space = "world"
                float3 outputs:out
            }
            def Shader "Offset"
            {
                uniform token info:id = "ND_subtract_vector3"
                float3 inputs:in1.connect = <\(p)/World.outputs:out>
                float3 inputs:in2.connect = <\(p).inputs:FogCenter>
                float3 outputs:out
            }
            def Shader "Len"
            {
                uniform token info:id = "ND_magnitude_vector3"
                float3 inputs:in.connect = <\(p)/Offset.outputs:out>
                float outputs:out
            }
            def Shader "Metres"
            {
                uniform token info:id = "ND_multiply_float"
                float inputs:in1.connect = <\(p)/Len.outputs:out>
                float inputs:in2.connect = <\(p).inputs:MetresPerUnit>
                float outputs:out
            }
            def Shader "Past"
            {
                uniform token info:id = "ND_subtract_float"
                float inputs:in1.connect = <\(p)/Metres.outputs:out>
                float inputs:in2.connect = <\(p).inputs:FogStart>
                float outputs:out
            }
            def Shader "Span"
            {
                uniform token info:id = "ND_subtract_float"
                float inputs:in1.connect = <\(p).inputs:FogEnd>
                float inputs:in2.connect = <\(p).inputs:FogStart>
                float outputs:out
            }
            def Shader "Ratio"
            {
                uniform token info:id = "ND_divide_float"
                float inputs:in1.connect = <\(p)/Past.outputs:out>
                float inputs:in2.connect = <\(p)/Span.outputs:out>
                float outputs:out
            }
            def Shader "T"
            {
                uniform token info:id = "ND_clamp_float"
                float inputs:in.connect = <\(p)/Ratio.outputs:out>
                float inputs:low = 0
                float inputs:high = 1
                float outputs:out
            }
            def Shader "F"
            {
                uniform token info:id = "ND_multiply_float"
                float inputs:in1.connect = <\(p)/T.outputs:out>
                float inputs:in2.connect = <\(p).inputs:FogAmount>
                float outputs:out
            }
            def Shader "FogRGB"
            {
                uniform token info:id = "ND_convert_vector3_color3"
                float3 inputs:in.connect = <\(p).inputs:FogColor>
                color3f outputs:out
            }
            def Shader "Fogged"
            {
                uniform token info:id = "ND_mix_color3"
                color3f inputs:fg.connect = <\(p)/FogRGB.outputs:out>
                color3f inputs:bg.connect = <\(p)/Sat.outputs:out>
                float inputs:mix.connect = <\(p)/F.outputs:out>
                color3f outputs:out
            }
        }
        """
    }
}
