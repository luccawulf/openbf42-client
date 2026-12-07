// SPDX-License-Identifier: GPL-3.0-or-later
// Vision Pro surround mode (0.21.0): the SwiftUI part. The app is UIKit; this opens a full
// immersive space with a Compositor Services layer and hands the layer to the game
// (vision_surround.mm), which draws both eyes from its own frame loop.
import CompositorServices
import SwiftUI
import UIKit

struct OpenBF42SurroundConfiguration: CompositorLayerConfiguration {
    func makeConfiguration(capabilities: LayerRenderer.Capabilities,
                           configuration: inout LayerRenderer.Configuration) {
        configuration.depthFormat = .depth32Float
        configuration.colorFormat = .bgra8Unorm_srgb
        configuration.isFoveationEnabled = false // later, when frame time needs it
        let layouts = capabilities.supportedLayouts(options: [])
        configuration.layout = layouts.contains(.dedicated) ? .dedicated : .shared
    }
}

final class OpenBF42SurroundScene: UIResponder, UIHostingSceneDelegate {
    static var rootScene: some Scene {
        ImmersiveSpace(id: "surround") {
            CompositorLayer(configuration: OpenBF42SurroundConfiguration()) { layer in
                openbf42SurroundStarted(layer)
            }
        }
        .immersionStyle(selection: Binding<any ImmersionStyle>.constant(FullImmersionStyle.full), in: .full)
    }
}

@_cdecl("openbf42OpenSurround")
public func openbf42OpenSurround() {
    MainActor.assumeIsolated { // called from the game's frame loop, on the main thread
        guard let request = UISceneSessionActivationRequest(hostingDelegateClass: OpenBF42SurroundScene.self, id: "surround") else {
            print("[surround] the immersive space could not be requested")
            return
        }
        UIApplication.shared.activateSceneSession(for: request) { error in
            print("[surround] the immersive space did not open: \(error.localizedDescription)")
        }
    }
}
