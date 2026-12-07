// SPDX-License-Identifier: GPL-3.0-or-later
// What the Swift side of the Vision Pro surround (vision_surround.swift) calls in the app.
#pragma once
#import <CompositorServices/CompositorServices.h>
#include "replay_bridge.h" // Replay Table (0.22.0)
#ifdef __cplusplus
extern "C" {
#endif
// The immersive space is open and its layer is ready to be drawn into.
void openbf42SurroundStarted(cp_layer_renderer_t layer);
#ifdef __cplusplus
}
#endif
