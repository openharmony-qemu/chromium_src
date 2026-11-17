// Copyright 2017 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_PUBLIC_PLATFORM_WEB_SURFACE_LAYER_BRIDGE_H_
#define THIRD_PARTY_BLINK_PUBLIC_PLATFORM_WEB_SURFACE_LAYER_BRIDGE_H_

#include <memory>

#include "cc/layers/surface_layer.h"
#include "components/viz/common/surfaces/surface_id.h"
#include "third_party/blink/public/platform/web_common.h"

namespace viz {
class FrameSinkId;
}

namespace blink {

// Listens for updates made on the cc::Layer by the WebSurfaceLayerBridge.
class BLINK_PLATFORM_EXPORT WebSurfaceLayerBridgeObserver {
 public:
  // Triggered by resizing or surface layer creation.
  virtual void OnWebLayerUpdated() = 0;

  // Called when a new contents cc layer is created.
  virtual void RegisterContentsLayer(cc::Layer*) = 0;

  // Called when a contents cc layer will be destroyed.
  virtual void UnregisterContentsLayer(cc::Layer*) = 0;

  // Called when a SurfaceLayer is activated.
  virtual void OnSurfaceIdUpdated(viz::SurfaceId surface_id) {}
};

// Maintains and exposes the SurfaceLayer.
class BLINK_PLATFORM_EXPORT WebSurfaceLayerBridge {
 public:
  // |parent_frame_sink_id| identifies the local root widget's FrameSinkId.
  static std::unique_ptr<WebSurfaceLayerBridge> Create(
      viz::FrameSinkId parent_frame_sink_id,
      WebSurfaceLayerBridgeObserver*,
      cc::UpdateSubmissionStateCB);
  virtual ~WebSurfaceLayerBridge();
  virtual cc::Layer* GetCcLayer() const = 0;
  virtual const viz::FrameSinkId& GetFrameSinkId() const = 0;
  virtual const viz::SurfaceId& GetSurfaceId() const = 0;
  virtual void SetContentsOpaque(bool) = 0;
  virtual void CreateSurfaceLayer() = 0;
  virtual void ClearObserver() = 0;
  virtual void RegisterFrameSinkHierarchy() = 0;
  virtual void UnregisterFrameSinkHierarchy() = 0;

#if BUILDFLAG(ARKWEB_CUSTOM_VIDEO_PLAYER)
  virtual void SetVideoRectChangeCallback(
      cc::SurfaceLayer::RectChangeCallback callback) {}
#endif  // ARKWEB_CUSTOM_VIDEO_PLAYER
#if BUILDFLAG(ARKWEB_VIDEO_ASSISTANT)
  virtual void SetLayerBoundsChangeCallback(
      cc::SurfaceLayer::LayerBoundsChangeCallback callback) {}
#endif  // ARKWEB_VIDEO_ASSISTANT
#if BUILDFLAG(ARKWEB_SAME_LAYER)
  virtual scoped_refptr<cc::SurfaceLayer> CreateSurfaceLayer(cc::SurfaceLayer::RectChangeCallback callback,
    cc::SurfaceLayer::RectVisibilityChangeCallback visibilitycallback,
    cc::SurfaceLayer::LayerRemovedVisibilityCallback layerRemovedCallback) {}
  virtual void SetStretchContentToFillBounds(bool stretch_content_to_fill_bounds) {}
#endif
  virtual void ReparentFrameSinkHierarchy(
      const viz::FrameSinkId& new_parent_frame_sink_id) = 0;
};

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_PUBLIC_PLATFORM_WEB_SURFACE_LAYER_BRIDGE_H_
