// SPDX-License-Identifier: GPL-3.0-or-later
// Throwaway install test for the native Vision Pro app (phase 0, 2026-12-06):
// a window with an Enter button, then a full immersive space with a sky-blue
// background and a coloured cube 2 m ahead that must stay put as the head moves.
// It proves the visionOS toolchain, signing and sideloading before real work.
import ARKit
import CompositorServices
import Metal
import QuartzCore
import SwiftUI
import simd

@main
struct InstallTestApp: App {
    @State private var style: ImmersionStyle = .full
    var body: some Scene {
        WindowGroup { LaunchView() }
        ImmersiveSpace(id: "test") {
            CompositorLayer(configuration: TestConfiguration()) { layerRenderer in
                let renderer = TestRenderer(layerRenderer)
                let thread = Thread { renderer.renderLoop() }
                thread.name = "OpenBF42 install test renderer"
                thread.qualityOfService = .userInteractive
                thread.start()
            }
        }
        .immersionStyle(selection: $style, in: .full)
    }
}

struct LaunchView: View {
    @Environment(\.openImmersiveSpace) private var openImmersiveSpace
    @State private var status = "Press Enter, then look around: the cube should stay 2 m ahead of where you started."
    var body: some View {
        VStack(spacing: 24) {
            Text("OpenBF42 Vision Pro install test").font(.largeTitle)
            Text(status).multilineTextAlignment(.center)
            Button("Enter") {
                Task {
                    switch await openImmersiveSpace(id: "test") {
                    case .opened: status = "Opened. Close the space with the Digital Crown."
                    case .error: status = "The immersive space failed to open."
                    default: status = "The immersive space was not opened."
                    }
                }
            }
            .font(.title)
        }
        .padding(48)
    }
}

struct TestConfiguration: CompositorLayerConfiguration {
    func makeConfiguration(capabilities: LayerRenderer.Capabilities,
                           configuration: inout LayerRenderer.Configuration) {
        configuration.depthFormat = .depth32Float
        configuration.colorFormat = .bgra8Unorm_srgb
        configuration.isFoveationEnabled = false
        let layouts = capabilities.supportedLayouts(options: [])
        configuration.layout = layouts.contains(.dedicated) ? .dedicated : .shared
    }
}

private struct Vertex { var position: SIMD3<Float>; var colour: SIMD3<Float> }

private let shaderSource = """
#include <metal_stdlib>
using namespace metal;
struct Vertex { float3 position; float3 colour; };
struct Out { float4 position [[position]]; float3 colour; };
vertex Out cubeVertex(uint id [[vertex_id]], constant Vertex* vertices [[buffer(0)]],
                      constant float4x4& transform [[buffer(1)]]) {
    Out out; out.position = transform * float4(vertices[id].position, 1); out.colour = vertices[id].colour; return out;
}
fragment float4 cubeFragment(Out in [[stage_in]]) { return float4(in.colour, 1); }
"""

private func cubeVertices() -> [Vertex] {
    // Six faces, two triangles each; one colour per face.
    let faces: [(SIMD3<Float>, SIMD3<Float>, SIMD3<Float>, SIMD3<Float>)] = [
        (SIMD3(1, 0, 0), SIMD3(0, 1, 0), SIMD3(0, 0, 1), SIMD3(0.85, 0.25, 0.2)),
        (SIMD3(-1, 0, 0), SIMD3(0, 0, 1), SIMD3(0, 1, 0), SIMD3(0.2, 0.7, 0.3)),
        (SIMD3(0, 1, 0), SIMD3(0, 0, 1), SIMD3(1, 0, 0), SIMD3(0.95, 0.85, 0.3)),
        (SIMD3(0, -1, 0), SIMD3(1, 0, 0), SIMD3(0, 0, 1), SIMD3(0.4, 0.3, 0.2)),
        (SIMD3(0, 0, 1), SIMD3(1, 0, 0), SIMD3(0, 1, 0), SIMD3(0.25, 0.4, 0.9)),
        (SIMD3(0, 0, -1), SIMD3(0, 1, 0), SIMD3(1, 0, 0), SIMD3(0.8, 0.8, 0.8)),
    ]
    var result: [Vertex] = []
    for (normal, u, v, colour) in faces {
        let corners = [normal - u - v, normal + u - v, normal + u + v, normal - u + v].map { $0 * 0.5 }
        for index in [0, 1, 2, 0, 2, 3] { result.append(Vertex(position: corners[index], colour: colour)) }
    }
    return result
}

private func seconds(_ duration: Duration) -> TimeInterval {
    let parts = duration.components
    return TimeInterval(parts.seconds) + TimeInterval(parts.attoseconds) * 1e-18
}

final class TestRenderer {
    private let layerRenderer: LayerRenderer
    private let device: MTLDevice
    private let queue: MTLCommandQueue
    private let pipeline: MTLRenderPipelineState
    private let depthState: MTLDepthStencilState
    private let vertices: MTLBuffer
    private let vertexCount: Int
    private let session = ARKitSession()
    private let worldTracking = WorldTrackingProvider()
    // 0.3 m cube, 1.2 m up, 2 m ahead of where the space opened.
    private let model = simd_float4x4(columns: (SIMD4(0.3, 0, 0, 0), SIMD4(0, 0.3, 0, 0), SIMD4(0, 0, 0.3, 0), SIMD4(0, 1.2, -2, 1)))

    init(_ layerRenderer: LayerRenderer) {
        self.layerRenderer = layerRenderer
        device = layerRenderer.device
        queue = device.makeCommandQueue()!
        let library = try! device.makeLibrary(source: shaderSource, options: nil)
        let description = MTLRenderPipelineDescriptor()
        description.vertexFunction = library.makeFunction(name: "cubeVertex")
        description.fragmentFunction = library.makeFunction(name: "cubeFragment")
        description.colorAttachments[0].pixelFormat = layerRenderer.configuration.colorFormat
        description.depthAttachmentPixelFormat = layerRenderer.configuration.depthFormat
        pipeline = try! device.makeRenderPipelineState(descriptor: description)
        let depth = MTLDepthStencilDescriptor()
        depth.depthCompareFunction = .greater // the compositor uses reverse Z
        depth.isDepthWriteEnabled = true
        depthState = device.makeDepthStencilState(descriptor: depth)!
        let cube = cubeVertices()
        vertexCount = cube.count
        vertices = device.makeBuffer(bytes: cube, length: MemoryLayout<Vertex>.stride * cube.count)!
        let session = self.session, worldTracking = self.worldTracking
        Task { try? await session.run([worldTracking]) }
    }

    func renderLoop() {
        while true {
            switch layerRenderer.state {
            case .invalidated: return
            case .paused: layerRenderer.waitUntilRunning()
            default: autoreleasepool { renderFrame() }
            }
        }
    }

    private func renderFrame() {
        guard let frame = layerRenderer.queryNextFrame() else { return }
        frame.startUpdate()
        frame.endUpdate()
        guard let timing = frame.predictTiming() else { return }
        LayerRenderer.Clock().wait(until: timing.optimalInputTime)
        frame.startSubmission()
        guard let drawable = frame.queryDrawable() else { frame.endSubmission(); return }
        let time = seconds(LayerRenderer.Clock.Instant.epoch.duration(to: drawable.frameTiming.presentationTime))
        let anchor = worldTracking.queryDeviceAnchor(atTimestamp: time)
        drawable.deviceAnchor = anchor
        let head = anchor?.originFromAnchorTransform ?? matrix_identity_float4x4
        guard let commands = queue.makeCommandBuffer() else { frame.endSubmission(); return }
        for (index, view) in drawable.views.enumerated() {
            let map = view.textureMap
            let pass = MTLRenderPassDescriptor()
            pass.colorAttachments[0].texture = drawable.colorTextures[map.textureIndex]
            pass.colorAttachments[0].slice = map.sliceIndex
            pass.colorAttachments[0].loadAction = .clear
            pass.colorAttachments[0].clearColor = MTLClearColor(red: 0.55, green: 0.70, blue: 0.78, alpha: 1)
            pass.colorAttachments[0].storeAction = .store
            pass.depthAttachment.texture = drawable.depthTextures[map.textureIndex]
            pass.depthAttachment.slice = map.sliceIndex
            pass.depthAttachment.loadAction = .clear
            pass.depthAttachment.clearDepth = 0
            pass.depthAttachment.storeAction = .store
            guard let encoder = commands.makeRenderCommandEncoder(descriptor: pass) else { continue }
            encoder.setViewport(MTLViewport(originX: map.viewport.originX, originY: map.viewport.originY,
                                            width: map.viewport.width, height: map.viewport.height, znear: 0, zfar: 1))
            let viewMatrix = (head * view.transform).inverse
            let projection = drawable.computeProjection(convention: .rightUpBack, viewIndex: index)
            var transform = projection * viewMatrix * model
            encoder.setRenderPipelineState(pipeline)
            encoder.setDepthStencilState(depthState)
            encoder.setCullMode(.none)
            encoder.setVertexBuffer(vertices, offset: 0, index: 0)
            encoder.setVertexBytes(&transform, length: MemoryLayout<simd_float4x4>.stride, index: 1)
            encoder.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: vertexCount)
            encoder.endEncoding()
        }
        drawable.encodePresent(commandBuffer: commands)
        commands.commit()
        frame.endSubmission()
    }
}
