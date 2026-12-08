// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.7): the game's own lighting for buildings and terrain, and its fog, as a RealityKit
// shader-graph material made at run time from USDA text (nothing to bundle).
//
// The game draws a building lit by its lightmap as texture x 2 x the palette colour of its shade, with no
// sun term (viewer.mm lightmapFragment / bakedLight), and fogs linearly from start to end metres in the
// map's colour (worldFogAfter). RealityKit's lit material added the room's dim light and its ambient
// occlusion only darkens, so 0.22.6 came out far too dark. This material is unlit and does the game's
// maths: colour = texture(uv0) x lightmap(uv1) x LightScale, where the lightmap keeps the palette at half
// as the game stores it and LightScale = 2^2.2 undoes the doubling in linear light (textures are sRGB).
// Fog mixes towards the map's colour by the distance from FogCenter (a point in the room: the followed
// player or the table's centre), in map metres (MetresPerUnit = map metres per room metre).
//
// If the material cannot be made on the headset, buildings fall back to a plain unlit texture and the
// log says why ([replay] lines).
//
// 0.22.8: two more, each made on its own so one the headset refuses costs only itself:
// - Ground: the terrain as the game draws it (viewer.mm terrainFragment): colour map (uv0) x detail texture (uv1 x
//   DetailRepeat, one copy every 16 m) x 2, which in linear light is x 2^2.2 (DetailScale), with the same fog.
//   Refused, the ground takes the Solid material with its colour alone (0.22.7's look), else a plain unlit texture.
// - Swaying trees: Cut and Solid with a geometry modifier that moves each vertex as the game's TreeMesh sways it
//   (src/replay_statics.hpp TreeSwayIn: the move, rate, origin and phase in uv2..uv5), around SwayCentre, fading out
//   between 28 and 40 m. Refused, the trees stand still in the plain Cut and Solid.
// - Leaf cards (0.22.8): the swaying material that also turns each card of a TreeMesh's sprites to face the camera
//   drawing it (the wearer on the table, the eye in the first-person window), as the game's tree sprite shader does
//   (viewer.mm: p += cameraRight x sprite.x + cameraUp x sprite.y); the corner offsets in uv6. Refused, the cards
//   stand where the bridge put them, facing the table's +z.
// The geometry modifier's node is ND_realitykit_geometrymodifier_2_0_vertexshader, as Apple's ShaderGraph reference
// names it (Geometry Modifier (RealityKit); its 0.22.8 first build also tried the older name, no longer needed). The
// camera is ND_realitykit_cameraposition_vector3 (Camera Position (RealityKit)). Its reference gives it a space input
// whose default is world; rather than trust that "object" is honoured (a camera in the wrong space would still load
// and turn the cards to a wrong point, which no fallback would catch), the cards take the camera in world space and
// bring it into the cards' own space with Geometry Modifier World To Model, by whichever way of applying that matrix
// takes the vertex's own world position (Position, "world") back to its object position (Position, "object"). Should
// RealityKit refuse that graph, a second one asks Camera Position for "object" directly; refused too, cards stand fixed.
import Foundation
import RealityKit
import UIKit

@MainActor
enum ReplayLitMaterial {
    struct Templates { let cut: ShaderGraphMaterial; let solid: ShaderGraphMaterial }
    private static var templates: Templates?
    private static var failed = false

    static func load() async -> Templates? {
        if let templates { return templates }
        if failed { return nil }
        do {
            let data = Data(usda.utf8)
            let made = Templates(cut: try await ShaderGraphMaterial(named: "/Root/Cut", from: data),
                                 solid: try await ShaderGraphMaterial(named: "/Root/Solid", from: data))
            templates = made
            replayLog("[replay] the game's lighting material is ready")
            return made
        } catch {
            failed = true
            replayLog("[replay] the game's lighting material did not load, plain textures instead: \(error)")
            return nil
        }
    }

    // 2^2.2: the game doubles the lightmap in gamma space; in linear light that is this factor.
    static let lightScale: Float = 4.59

    // One material per surface: texture, lightmap (or the plain-light texture), cut-out reference.
    static func make(_ templates: Templates, texture: MaterialParameters.Texture?, lightmap: MaterialParameters.Texture,
                     cutRef: Float?, twoSided: Bool) -> ShaderGraphMaterial {
        var material = cutRef != nil ? templates.cut : templates.solid
        if let texture { try? material.setParameter(name: "Texture", value: .texture(texture)) }
        try? material.setParameter(name: "Lightmap", value: .texture(lightmap))
        try? material.setParameter(name: "LightScale", value: .float(lightScale))
        if let cutRef { try? material.setParameter(name: "OpacityThreshold", value: .float(cutRef)) }
        if twoSided { material.faceCulling = .none }
        return material
    }

    // The fog's settings; amount 0 turns it off.
    static func setFog(_ material: inout ShaderGraphMaterial, amount: Float, centre: SIMD3<Float>, metresPerUnit: Float,
                       start: Float, end: Float, colour: SIMD3<Float>) {
        try? material.setParameter(name: "FogAmount", value: .float(amount))
        try? material.setParameter(name: "FogCenter", value: .simd3Float(centre))
        try? material.setParameter(name: "MetresPerUnit", value: .float(metresPerUnit))
        try? material.setParameter(name: "FogStart", value: .float(start))
        try? material.setParameter(name: "FogEnd", value: .float(max(end, start + 1)))
        try? material.setParameter(name: "FogColor", value: .simd3Float(colour))
    }

    // MARK: The ground (0.22.8)

    private static var ground: ShaderGraphMaterial?
    private static var groundFailed = false

    static func loadGround() async -> ShaderGraphMaterial? {
        if let ground { return ground }
        if groundFailed { return nil }
        do {
            let made = try await ShaderGraphMaterial(named: "/Root/Ground", from: Data(groundUsda.utf8))
            ground = made
            replayLog("[replay] the game's ground material is ready (colour x detail x 2)")
            return made
        } catch {
            groundFailed = true
            replayLog("[replay] the game's ground material did not load, the colour map alone instead: \(error)")
            return nil
        }
    }

    // 2^2.2: the game doubles colour x detail in gamma space (terrainFragment); in linear light that is this factor.
    static let detailScale: Float = 4.59

    // One chunk of the ground: its picture, the level's detail texture, and how many times the detail repeats across
    // the map (the map's size / 16 m).
    static func makeGround(_ template: ShaderGraphMaterial, texture: MaterialParameters.Texture, detail: MaterialParameters.Texture,
                           detailRepeat: Float) -> ShaderGraphMaterial {
        var material = template
        try? material.setParameter(name: "Texture", value: .texture(texture))
        try? material.setParameter(name: "Detail", value: .texture(detail))
        try? material.setParameter(name: "DetailRepeat", value: .float(detailRepeat))
        try? material.setParameter(name: "DetailScale", value: .float(detailScale))
        return material
    }

    // MARK: Swaying trees (0.22.8)

    private static var sway: Templates?, cards: Templates?
    private static var swayFailed = false, cardsFailed = false
    // Apple's ShaderGraph reference: Geometry Modifier (RealityKit).
    static let geometryModifierNode = "ND_realitykit_geometrymodifier_2_0_vertexshader"

    static func loadSway() async -> Templates? {
        if let sway { return sway }
        if swayFailed { return nil }
        do {
            let data = Data(swayUsda.utf8)
            let made = Templates(cut: try await ShaderGraphMaterial(named: "/Root/SwayCut", from: data),
                                 solid: try await ShaderGraphMaterial(named: "/Root/SwaySolid", from: data))
            sway = made
            replayLog("[replay] the swaying trees' material is ready")
            return made
        } catch {
            swayFailed = true
            replayLog("[replay] the swaying trees' material did not load, the trees stand still: \(error)")
            return nil
        }
    }

    // The leaf cards' material (0.22.8): sway and the turn to the camera; the camera brought into the cards' space
    // from world space first, else asked for in object space (see the header).
    static func loadCards() async -> Templates? {
        if let cards { return cards }
        if cardsFailed { return nil }
        for (moves, how) in [(Moves.cards, "camera from world space"), (Moves.cardsObject, "camera asked for in object space")] {
            do {
                let data = Data(cardUsda(moves).utf8)
                let made = Templates(cut: try await ShaderGraphMaterial(named: "/Root/CardCut", from: data),
                                     solid: try await ShaderGraphMaterial(named: "/Root/CardSolid", from: data))
                cards = made
                replayLog("[replay] the leaf cards' material is ready, they face the viewer (\(how))")
                return made
            } catch {
                replayLog("[replay] the leaf cards' material (\(how)) did not load: \(error)")
            }
        }
        cardsFailed = true
        replayLog("[replay] the leaf cards stand fixed")
        return nil
    }

    // The game sways a tree within lodDistance (40 m) of the camera, fading out from 0.7 of it (tree_sway.hpp).
    static let swayLimit: Float = 40 * 40, swayBand: Float = (40 * 0.7) * (40 * 0.7)

    // time: seconds (kept small: it is wrapped by the caller); centre: the camera in the trees' own metres (the map's);
    // amount 0 stills them.
    static func setSway(_ material: inout ShaderGraphMaterial, time: Float, centre: SIMD3<Float>, amount: Float) {
        try? material.setParameter(name: "SwayTime", value: .float(time))
        try? material.setParameter(name: "SwayCentre", value: .simd3Float(centre))
        try? material.setParameter(name: "SwayAmount", value: .float(amount))
    }

    // Real time for the sway, wrapped each hour so the float keeps its precision (a jump once an hour).
    static func swayTime(_ now: Double) -> Float { Float(now.truncatingRemainder(dividingBy: 3600)) }

    // MARK: The USDA

    static let usda: String = document("""
    \(material("Cut", opacity: true))
    \(material("Solid", opacity: false))
    """)

    static let groundUsda: String = document(groundMaterial("Ground"))

    static let swayUsda: String = document("""
    \(material("SwayCut", opacity: true, moves: .sway))
    \(material("SwaySolid", opacity: false, moves: .sway))
    """)

    static func cardUsda(_ moves: Moves) -> String {
        document("""
        \(material("CardCut", opacity: true, moves: moves))
        \(material("CardSolid", opacity: false, moves: moves))
        """)
    }

    private static func document(_ materials: String) -> String {
        """
        #usda 1.0
        (
            defaultPrim = "Root"
            metersPerUnit = 1
            upAxis = "Y"
        )
        def Xform "Root"
        {
        \(materials)
        }
        """
    }

    // What a material's geometry modifier does (0.22.8): nothing, sway, or sway and turn leaf cards to the camera.
    // cardsObject: the cards' second try, the camera asked for in object space.
    enum Moves { case none, sway, cards, cardsObject }

    // `opacity`: a cut-out material reads the texture's alpha against OpacityThreshold; a solid one never
    // connects opacity, so RealityKit keeps it in the opaque pass. `moves` (0.22.8): its geometry modifier.
    private static func material(_ name: String, opacity: Bool, moves: Moves = .none) -> String {
        let p = "/Root/\(name)"
        let opacityLines = opacity ? """
                float inputs:opacity.connect = <\(p)/Ch.outputs:outa>
                float inputs:opacityThreshold.connect = <\(p).inputs:OpacityThreshold>
        """ : ""
        let swayInputs = moves == .none ? "" : """
            float inputs:SwayTime = 0
            float3 inputs:SwayCentre = (0, -100000, 0)
            float inputs:SwayAmount = 0
            float inputs:SwayLimit = \(swayLimit)
            float inputs:SwayBand = \(swayBand)
        """
        let vertex = moves == .none ? "token outputs:realitykit:vertex" : "token outputs:realitykit:vertex.connect = <\(p)/Modifier.outputs:out>"
        return """
        def Material "\(name)"
        {
            asset inputs:Texture
            asset inputs:Lightmap
            float inputs:LightScale = 4.59
            float inputs:OpacityThreshold = 0.5
            float3 inputs:FogCenter = (0, 0, 0)
            float inputs:MetresPerUnit = 1
            float inputs:FogStart = 75
            float inputs:FogEnd = 500
            float3 inputs:FogColor = (1, 1, 1)
            float inputs:FogAmount = 0
        \(swayInputs)
            token outputs:mtlx:surface.connect = <\(p)/Surface.outputs:out>
            \(vertex)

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
            def Shader "UV1"
            {
                uniform token info:id = "ND_texcoord_vector2"
                int inputs:index = 1
                float2 outputs:out
            }
            def Shader "Albedo"
            {
                uniform token info:id = "ND_image_color4"
                asset inputs:file.connect = <\(p).inputs:Texture>
                float2 inputs:texcoord.connect = <\(p)/UV0.outputs:out>
                string inputs:uaddressmode = "periodic"
                string inputs:vaddressmode = "periodic"
                color4f inputs:default = (1, 1, 1, 1)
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
            def Shader "Light"
            {
                uniform token info:id = "ND_image_color3"
                asset inputs:file.connect = <\(p).inputs:Lightmap>
                float2 inputs:texcoord.connect = <\(p)/UV1.outputs:out>
                string inputs:uaddressmode = "clamp"
                string inputs:vaddressmode = "clamp"
                color3f inputs:default = (0.2176, 0.2176, 0.2176)
                color3f outputs:out
            }
            def Shader "Lit"
            {
                uniform token info:id = "ND_multiply_color3"
                color3f inputs:in1.connect = <\(p)/RGB.outputs:out>
                color3f inputs:in2.connect = <\(p)/Light.outputs:out>
                color3f outputs:out
            }
            def Shader "Scaled"
            {
                uniform token info:id = "ND_multiply_color3FA"
                color3f inputs:in1.connect = <\(p)/Lit.outputs:out>
                float inputs:in2.connect = <\(p).inputs:LightScale>
                color3f outputs:out
            }
            def Shader "Sat"
            {
                uniform token info:id = "ND_clamp_color3FA"
                color3f inputs:in.connect = <\(p)/Scaled.outputs:out>
                float inputs:low = 0
                float inputs:high = 1
                color3f outputs:out
            }
        \(fogNodes(p, from: "Sat"))
        \(moves == .none ? "" : swayNodes(p, cards: moves == .cards || moves == .cardsObject, worldCamera: moves == .cards))
        }
        """
    }

    // The ground (0.22.8): colour (uv0, held at the chunk's edges) x detail (uv1 x DetailRepeat, repeating) x
    // DetailScale, clamped, then the fog. Without a picture the colour is the game's flat green, without a detail
    // texture plain grey (128: x 2 leaves the colour as it is).
    private static func groundMaterial(_ name: String) -> String {
        let p = "/Root/\(name)"
        return """
        def Material "\(name)"
        {
            asset inputs:Texture
            asset inputs:Detail
            float inputs:DetailRepeat = 128
            float inputs:DetailScale = 4.59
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
                token outputs:out
            }
            def Shader "UV0"
            {
                uniform token info:id = "ND_texcoord_vector2"
                int inputs:index = 0
                float2 outputs:out
            }
            def Shader "UV1"
            {
                uniform token info:id = "ND_texcoord_vector2"
                int inputs:index = 1
                float2 outputs:out
            }
            def Shader "Colour"
            {
                uniform token info:id = "ND_image_color3"
                asset inputs:file.connect = <\(p).inputs:Texture>
                float2 inputs:texcoord.connect = <\(p)/UV0.outputs:out>
                string inputs:uaddressmode = "clamp"
                string inputs:vaddressmode = "clamp"
                color3f inputs:default = (0.109, 0.151, 0.066)
                color3f outputs:out
            }
            def Shader "DetailUV"
            {
                uniform token info:id = "ND_multiply_vector2FA"
                float2 inputs:in1.connect = <\(p)/UV1.outputs:out>
                float inputs:in2.connect = <\(p).inputs:DetailRepeat>
                float2 outputs:out
            }
            def Shader "Grain"
            {
                uniform token info:id = "ND_image_color3"
                asset inputs:file.connect = <\(p).inputs:Detail>
                float2 inputs:texcoord.connect = <\(p)/DetailUV.outputs:out>
                string inputs:uaddressmode = "periodic"
                string inputs:vaddressmode = "periodic"
                color3f inputs:default = (0.2176, 0.2176, 0.2176)
                color3f outputs:out
            }
            def Shader "Lit"
            {
                uniform token info:id = "ND_multiply_color3"
                color3f inputs:in1.connect = <\(p)/Colour.outputs:out>
                color3f inputs:in2.connect = <\(p)/Grain.outputs:out>
                color3f outputs:out
            }
            def Shader "Scaled"
            {
                uniform token info:id = "ND_multiply_color3FA"
                color3f inputs:in1.connect = <\(p)/Lit.outputs:out>
                float inputs:in2.connect = <\(p).inputs:DetailScale>
                color3f outputs:out
            }
            def Shader "Sat"
            {
                uniform token info:id = "ND_clamp_color3FA"
                color3f inputs:in.connect = <\(p)/Scaled.outputs:out>
                float inputs:low = 0
                float inputs:high = 1
                color3f outputs:out
            }
        \(fogNodes(p, from: "Sat"))
        }
        """
    }

    // The fog (0.22.7): the colour `from` mixed towards FogColor by the distance from FogCenter, in map metres.
    private static func fogNodes(_ p: String, from colour: String) -> String {
        """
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
                color3f inputs:bg.connect = <\(p)/\(colour).outputs:out>
                float inputs:mix.connect = <\(p)/F.outputs:out>
                color3f outputs:out
            }
        """
    }

    // A swaying tree's vertex (0.22.8; 0.22.9 four floats a channel): uv2 (move x, y, z, rate), uv3 (origin x, y, z, phase),
    // as src/replay_statics.hpp keeps them (SwaySlot; tests/replay_statics.cpp reads this graph's wiring back). offset = move x sin(rate SwayTime + phase) x fade x SwayAmount, where fade
    // = clamp((SwayLimit - d^2) / SwayBand, 0, 1) for the tree's origin d metres from SwayCentre (the game's own fade).
    // `cards`: a leaf card's vertex also has uv4 (x, y: its corner, right and up of its centre, in metres), and stands at
    // centre + corner facing +z; it turns to the camera: centre + right x corner.x + up x corner.y, with right and up
    // square to the line from the camera (up as near the map's up as that allows; a hair of +x keeps them defined
    // looking straight down).
    private static func swayNodes(_ p: String, cards: Bool, worldCamera: Bool) -> String {
        var uv = ""
        // 0.22.9: RealityKit keeps uv2..uv7 as four floats (its UV2..UV7 geomprops are vector4, read by
        // ND_texcoord_vector4); 0.22.8 read them as pairs with ND_texcoord_vector2, which gave nothing, so no tree swayed.
        for i in 2...(cards ? 4 : 3) {
            uv += """
                def Shader "UV\(i)"
                {
                    uniform token info:id = "ND_texcoord_vector4"
                    int inputs:index = \(i)
                    float4 outputs:out
                }
                def Shader "Sep\(i)"
                {
                    uniform token info:id = "ND_separate4_vector4"
                    float4 inputs:in.connect = <\(p)/UV\(i).outputs:out>
                    float outputs:outx
                    float outputs:outy
                    float outputs:outz
                    float outputs:outw
                }

            """
        }
        return uv + """
            def Shader "Move"
            {
                uniform token info:id = "ND_combine3_vector3"
                float inputs:in1.connect = <\(p)/Sep2.outputs:outx>
                float inputs:in2.connect = <\(p)/Sep2.outputs:outy>
                float inputs:in3.connect = <\(p)/Sep2.outputs:outz>
                float3 outputs:out
            }
            def Shader "Pivot"
            {
                uniform token info:id = "ND_combine3_vector3"
                float inputs:in1.connect = <\(p)/Sep3.outputs:outx>
                float inputs:in2.connect = <\(p)/Sep3.outputs:outy>
                float inputs:in3.connect = <\(p)/Sep3.outputs:outz>
                float3 outputs:out
            }
            def Shader "Turn"
            {
                uniform token info:id = "ND_multiply_float"
                float inputs:in1.connect = <\(p)/Sep2.outputs:outw>
                float inputs:in2.connect = <\(p).inputs:SwayTime>
                float outputs:out
            }
            def Shader "Angle"
            {
                uniform token info:id = "ND_add_float"
                float inputs:in1.connect = <\(p)/Turn.outputs:out>
                float inputs:in2.connect = <\(p)/Sep3.outputs:outw>
                float outputs:out
            }
            def Shader "Wave"
            {
                uniform token info:id = "ND_sin_float"
                float inputs:in.connect = <\(p)/Angle.outputs:out>
                float outputs:out
            }
            def Shader "Away"
            {
                uniform token info:id = "ND_subtract_vector3"
                float3 inputs:in1.connect = <\(p)/Pivot.outputs:out>
                float3 inputs:in2.connect = <\(p).inputs:SwayCentre>
                float3 outputs:out
            }
            def Shader "Reach"
            {
                uniform token info:id = "ND_magnitude_vector3"
                float3 inputs:in.connect = <\(p)/Away.outputs:out>
                float outputs:out
            }
            def Shader "Reach2"
            {
                uniform token info:id = "ND_multiply_float"
                float inputs:in1.connect = <\(p)/Reach.outputs:out>
                float inputs:in2.connect = <\(p)/Reach.outputs:out>
                float outputs:out
            }
            def Shader "Inside"
            {
                uniform token info:id = "ND_subtract_float"
                float inputs:in1.connect = <\(p).inputs:SwayLimit>
                float inputs:in2.connect = <\(p)/Reach2.outputs:out>
                float outputs:out
            }
            def Shader "Ramp"
            {
                uniform token info:id = "ND_divide_float"
                float inputs:in1.connect = <\(p)/Inside.outputs:out>
                float inputs:in2.connect = <\(p).inputs:SwayBand>
                float outputs:out
            }
            def Shader "Fade"
            {
                uniform token info:id = "ND_clamp_float"
                float inputs:in.connect = <\(p)/Ramp.outputs:out>
                float inputs:low = 0
                float inputs:high = 1
                float outputs:out
            }
            def Shader "Faded"
            {
                uniform token info:id = "ND_multiply_float"
                float inputs:in1.connect = <\(p)/Wave.outputs:out>
                float inputs:in2.connect = <\(p)/Fade.outputs:out>
                float outputs:out
            }
            def Shader "Amount"
            {
                uniform token info:id = "ND_multiply_float"
                float inputs:in1.connect = <\(p)/Faded.outputs:out>
                float inputs:in2.connect = <\(p).inputs:SwayAmount>
                float outputs:out
            }
            def Shader "Push"
            {
                uniform token info:id = "ND_multiply_vector3FA"
                float3 inputs:in1.connect = <\(p)/Move.outputs:out>
                float inputs:in2.connect = <\(p)/Amount.outputs:out>
                float3 outputs:out
            }

        """ + (cards ? cardNodes(p, worldCamera: worldCamera) : "") + """
            def Shader "Modifier"
            {
                uniform token info:id = "\(geometryModifierNode)"
                float3 inputs:modelPositionOffset.connect = <\(p)/\(cards ? "Total" : "Push").outputs:out>
                token outputs:out
            }
        """
    }

    // The leaf card's turn (0.22.8), added to the sway (Push) as Total. worldCamera: the camera found as the header says.
    private static func cardNodes(_ p: String, worldCamera: Bool) -> String {
        (worldCamera ? worldEye(p) : """
            def Shader "Eye"
            {
                uniform token info:id = "ND_realitykit_cameraposition_vector3"
                string inputs:space = "object"
                float3 outputs:out
            }

        """) + """
            def Shader "Here"
            {
                uniform token info:id = "ND_position_vector3"
                string inputs:space = "object"
                float3 outputs:out
            }
            def Shader "Corner"
            {
                uniform token info:id = "ND_combine3_vector3"
                float inputs:in1.connect = <\(p)/Sep4.outputs:outx>
                float inputs:in2.connect = <\(p)/Sep4.outputs:outy>
                float inputs:in3 = 0
                float3 outputs:out
            }
            def Shader "Centre"
            {
                uniform token info:id = "ND_subtract_vector3"
                float3 inputs:in1.connect = <\(p)/Here.outputs:out>
                float3 inputs:in2.connect = <\(p)/Corner.outputs:out>
                float3 outputs:out
            }
            def Shader "Look"
            {
                uniform token info:id = "ND_subtract_vector3"
                float3 inputs:in1.connect = <\(p)/Eye.outputs:out>
                float3 inputs:in2.connect = <\(p)/Centre.outputs:out>
                float3 outputs:out
            }
            def Shader "Facing"
            {
                uniform token info:id = "ND_normalize_vector3"
                float3 inputs:in.connect = <\(p)/Look.outputs:out>
                float3 outputs:out
            }
            def Shader "Across"
            {
                uniform token info:id = "ND_crossproduct_vector3"
                float3 inputs:in1 = (0, 1, 0)
                float3 inputs:in2.connect = <\(p)/Facing.outputs:out>
                float3 outputs:out
            }
            def Shader "Steady"
            {
                uniform token info:id = "ND_add_vector3"
                float3 inputs:in1.connect = <\(p)/Across.outputs:out>
                float3 inputs:in2 = (0.0001, 0, 0)
                float3 outputs:out
            }
            def Shader "Right"
            {
                uniform token info:id = "ND_normalize_vector3"
                float3 inputs:in.connect = <\(p)/Steady.outputs:out>
                float3 outputs:out
            }
            def Shader "Up"
            {
                uniform token info:id = "ND_crossproduct_vector3"
                float3 inputs:in1.connect = <\(p)/Facing.outputs:out>
                float3 inputs:in2.connect = <\(p)/Right.outputs:out>
                float3 outputs:out
            }
            def Shader "AlongRight"
            {
                uniform token info:id = "ND_multiply_vector3FA"
                float3 inputs:in1.connect = <\(p)/Right.outputs:out>
                float inputs:in2.connect = <\(p)/Sep4.outputs:outx>
                float3 outputs:out
            }
            def Shader "AlongUp"
            {
                uniform token info:id = "ND_multiply_vector3FA"
                float3 inputs:in1.connect = <\(p)/Up.outputs:out>
                float inputs:in2.connect = <\(p)/Sep4.outputs:outy>
                float3 outputs:out
            }
            def Shader "Turned"
            {
                uniform token info:id = "ND_add_vector3"
                float3 inputs:in1.connect = <\(p)/AlongRight.outputs:out>
                float3 inputs:in2.connect = <\(p)/AlongUp.outputs:out>
                float3 outputs:out
            }
            def Shader "Card"
            {
                uniform token info:id = "ND_subtract_vector3"
                float3 inputs:in1.connect = <\(p)/Turned.outputs:out>
                float3 inputs:in2.connect = <\(p)/Corner.outputs:out>
                float3 outputs:out
            }
            def Shader "Total"
            {
                uniform token info:id = "ND_add_vector3"
                float3 inputs:in1.connect = <\(p)/Push.outputs:out>
                float3 inputs:in2.connect = <\(p)/Card.outputs:out>
                float3 outputs:out
            }

        """
    }

    // The camera in the cards' own space (0.22.8), whatever space Camera Position is in by default or by request: its
    // world position through World To Model, applied either way round (the matrix or its transpose); the way that takes
    // this vertex's world position back to its object position (Here) is the right one. Should neither come within half
    // a metre of it (the matrix applied some third way), the camera asked for in object space instead. As Eye.
    private static func worldEye(_ p: String) -> String {
        var nodes = """
            def Shader "HereWorld"
            {
                uniform token info:id = "ND_position_vector3"
                string inputs:space = "world"
                float3 outputs:out
            }
            def Shader "EyeWorld"
            {
                uniform token info:id = "ND_realitykit_cameraposition_vector3"
                string inputs:space = "world"
                float3 outputs:out
            }
            def Shader "ToModel"
            {
                uniform token info:id = "ND_realitykit_geometry_modifier_world_to_model"
                matrix4d outputs:out
            }
            def Shader "ToModelT"
            {
                uniform token info:id = "ND_transpose_matrix44"
                matrix4d inputs:in.connect = <\(p)/ToModel.outputs:out>
                matrix4d outputs:out
            }

        """
        for (way, matrix) in [("A", "ToModel"), ("B", "ToModelT")] {
            nodes += """
                def Shader "Here\(way)"
                {
                    uniform token info:id = "ND_transformmatrix_vector3M4"
                    float3 inputs:in.connect = <\(p)/HereWorld.outputs:out>
                    matrix4d inputs:mat.connect = <\(p)/\(matrix).outputs:out>
                    float3 outputs:out
                }
                def Shader "Miss\(way)"
                {
                    uniform token info:id = "ND_subtract_vector3"
                    float3 inputs:in1.connect = <\(p)/Here\(way).outputs:out>
                    float3 inputs:in2.connect = <\(p)/Here.outputs:out>
                    float3 outputs:out
                }
                def Shader "MissLen\(way)"
                {
                    uniform token info:id = "ND_magnitude_vector3"
                    float3 inputs:in.connect = <\(p)/Miss\(way).outputs:out>
                    float outputs:out
                }
                def Shader "Eye\(way)"
                {
                    uniform token info:id = "ND_transformmatrix_vector3M4"
                    float3 inputs:in.connect = <\(p)/EyeWorld.outputs:out>
                    matrix4d inputs:mat.connect = <\(p)/\(matrix).outputs:out>
                    float3 outputs:out
                }

            """
        }
        return nodes + """
            def Shader "EyeChosen"
            {
                uniform token info:id = "ND_ifgreater_vector3"
                float inputs:value1.connect = <\(p)/MissLenA.outputs:out>
                float inputs:value2.connect = <\(p)/MissLenB.outputs:out>
                float3 inputs:in1.connect = <\(p)/EyeB.outputs:out>
                float3 inputs:in2.connect = <\(p)/EyeA.outputs:out>
                float3 outputs:out
            }
            def Shader "MissLeast"
            {
                uniform token info:id = "ND_min_float"
                float inputs:in1.connect = <\(p)/MissLenA.outputs:out>
                float inputs:in2.connect = <\(p)/MissLenB.outputs:out>
                float outputs:out
            }
            def Shader "EyeObject"
            {
                uniform token info:id = "ND_realitykit_cameraposition_vector3"
                string inputs:space = "object"
                float3 outputs:out
            }
            def Shader "Eye"
            {
                uniform token info:id = "ND_ifgreater_vector3"
                float inputs:value1.connect = <\(p)/MissLeast.outputs:out>
                float inputs:value2 = 0.5
                float3 inputs:in1.connect = <\(p)/EyeObject.outputs:out>
                float3 inputs:in2.connect = <\(p)/EyeChosen.outputs:out>
                float3 outputs:out
            }

        """
    }
}
