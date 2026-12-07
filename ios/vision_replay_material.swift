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
    \(material("Cut", opacity: true))
    \(material("Solid", opacity: false))
    }
    """

    // `opacity`: a cut-out material reads the texture's alpha against OpacityThreshold; a solid one never
    // connects opacity, so RealityKit keeps it in the opaque pass.
    private static func material(_ name: String, opacity: Bool) -> String {
        let p = "/Root/\(name)"
        let opacityLines = opacity ? """
                float inputs:opacity.connect = <\(p)/Ch.outputs:outa>
                float inputs:opacityThreshold.connect = <\(p).inputs:OpacityThreshold>
        """ : ""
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
