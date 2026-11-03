// Copyright 2018 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_BROWSER_PICTURE_IN_PICTURE_VIDEO_PICTURE_IN_PICTURE_WINDOW_CONTROLLER_IMPL_H_
#define CONTENT_BROWSER_PICTURE_IN_PICTURE_VIDEO_PICTURE_IN_PICTURE_WINDOW_CONTROLLER_IMPL_H_

#include <map>
#include <set>

#include "arkweb/build/features/features.h"
#include "base/time/time.h"
#include "components/viz/common/surfaces/parent_local_surface_id_allocator.h"
#include "content/common/content_export.h"
#include "content/public/browser/media_player_id.h"
#include "content/public/browser/video_picture_in_picture_window_controller.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "media/mojo/mojom/media_player.mojom.h"
#include "mojo/public/cpp/bindings/pending_associated_remote.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "services/media_session/public/mojom/media_session.mojom.h"
#include "third_party/blink/public/mojom/picture_in_picture/picture_in_picture.mojom.h"

namespace content {

class PictureInPictureServiceImpl;
class PictureInPictureSession;
class WebContents;
class WebContentsImpl;
enum class PictureInPictureResult;
#if BUILDFLAG(ARKWEB_PIP)
enum class PipNativeWindowBindResult : int;
#endif  // BUILDFLAG(ARKWEB_PIP)

// VideoPictureInPictureWindowControllerImpl is the corner stone of the video
// Picture-in-Picture feature in the //content layer. It handles the session
// creation requests (sent by the PictureInPictureServiceImpl), owns the session
// object and therefore handles its lifetime, and communicate with the rest of
// the browser. Requests to the WebContents are sent by the controller and it
// gets notified when the browser needs it to update the Picture-in-Picture
// session.
// The VideoPictureInPictureWindowControllerImpl is managing Picture-in-Picture
// at a WebContents level. If multiple calls request a Picture-in-Picture
// session either in the same frame or in different frames, the controller will
// handle creating the new session, stopping the current one and making sure the
// window is kept around when possible.
class CONTENT_EXPORT VideoPictureInPictureWindowControllerImpl
    : public VideoPictureInPictureWindowController,
      public WebContentsUserData<VideoPictureInPictureWindowControllerImpl>,
      public WebContentsObserver {
 public:
  VideoPictureInPictureWindowControllerImpl(
      const VideoPictureInPictureWindowControllerImpl&) = delete;
  VideoPictureInPictureWindowControllerImpl& operator=(
      const VideoPictureInPictureWindowControllerImpl&) = delete;

  ~VideoPictureInPictureWindowControllerImpl() override;

  using PlayerSet = std::set<int>;

  // PictureInPictureWindowController:
  void Show() override;
  void FocusInitiator() override;
  void Close(bool should_pause_video) override;
  void CloseAndFocusInitiator() override;
  void OnWindowDestroyed(bool should_pause_video) override;
  VideoOverlayWindow* GetWindowForTesting() override;
  void UpdateLayerBounds() override;
  bool IsPlayerActive() override;
  WebContents* GetWebContents() override;
  WebContents* GetChildWebContents() override;
  bool TogglePlayPause() override;
  void Play() override;
  void Pause() override;
  void SkipAd() override;
  void NextTrack() override;
  void PreviousTrack() override;
  void ToggleMicrophone() override;
  void ToggleCamera() override;
  void HangUp() override;
  void PreviousSlide() override;
  void NextSlide() override;
  void SeekTo(base::TimeDelta time) override;
  void SetOnWindowCreatedNotifyObserversCallback(
      base::OnceClosure on_window_created_notify_observers_callback) override;

  const gfx::Rect& GetSourceBounds() const override;
  void GetMediaImage(
      const media_session::MediaImage& image,
      int minimum_size_px,
      int desired_size_px,
      MediaSession::GetMediaImageBitmapCallback callback) override;
  std::optional<gfx::Rect> GetWindowBounds() override;

  std::optional<url::Origin> GetOrigin() override;
  void SetOrigin(std::optional<url::Origin> origin);

  // Called by the MediaSessionImpl when the MediaSessionInfo changes.
  void MediaSessionInfoChanged(
      const media_session::mojom::MediaSessionInfoPtr& info);

  void MediaSessionActionsChanged(
      const std::set<media_session::mojom::MediaSessionAction>& actions);

  void MediaSessionPositionChanged(
      const std::optional<media_session::MediaPosition>& media_position);

  void MediaSessionImagesChanged(
      const base::flat_map<media_session::mojom::MediaSessionImageType,
                           std::vector<media_session::MediaImage>>& images);

  void MediaSessionMetadataChanged(
      const std::optional<media_session::MediaMetadata>& metadata);

  gfx::Size GetSize();

  // WebContentsObserver:
  void MediaStartedPlaying(const MediaPlayerInfo&,
                           const MediaPlayerId&) override;
  void MediaStoppedPlaying(const MediaPlayerInfo&,
                           const MediaPlayerId&,
                           WebContentsObserver::MediaStoppedReason) override;
  void WebContentsDestroyed() override;

  // Embeds a surface in the Picture-in-Picture window.
  void EmbedSurface(const viz::SurfaceId& surface_id,
                    const gfx::Size& natural_size);

  void SetShowPlayPauseButton(bool show_play_pause_button);

  void SetMediaPosition(const media_session::MediaPosition& media_position);

  // Called by PictureInPictureSession when a media player enters or leaves
  // Picture-in-Picture.
  void OnPictureInPictureStateChanged(const MediaPlayerId& player_id,
                                      bool is_picture_in_picture);

  // Called by PictureInPictureServiceImpl when a session request is received.
  // The call should return the |session_remote| and |window_size| as out
  // params. A failure to create the session should be expressed with an empty
  // |window_size| and uninitialized |session_remote|.
  // Returns whether the session creation was successful.
  PictureInPictureResult StartSession(
      PictureInPictureServiceImpl* service,
      const MediaPlayerId&,
      mojo::PendingAssociatedRemote<media::mojom::MediaPlayer> player_remote,
      const viz::SurfaceId& surface_id,
      const gfx::Size& natural_size,
      bool show_play_pause_button,
      mojo::PendingRemote<blink::mojom::PictureInPictureSessionObserver>,
      const gfx::Rect& source_bounds,
      mojo::PendingRemote<blink::mojom::PictureInPictureSession>*
          session_remote,
      gfx::Size* window_size);

  // Called by PictureInPictureServiceImpl when the service is about to be
  // destroyed. It allows |this| to close the |active_session_| if it is
  // associated with the service.
  void OnServiceDeleted(PictureInPictureServiceImpl* service);

  PictureInPictureSession* active_session_for_testing() const {
    return active_session_.get();
  }

#if BUILDFLAG(ARKWEB_PIP)
  PictureInPictureResult StartSessionExt(
      PictureInPictureServiceImpl* service,
      const MediaPlayerId&,
      mojo::PendingAssociatedRemote<media::mojom::MediaPlayer> player_remote,
      const viz::SurfaceId& surface_id,
      const gfx::Size& natural_size,
      bool show_play_pause_button,
      mojo::PendingRemote<blink::mojom::PictureInPictureSessionObserver>,
      const gfx::Rect& source_bounds,
      mojo::PendingRemote<blink::mojom::PictureInPictureSession>*
          session_remote,
      gfx::Size* window_size,
      blink::mojom::PipVideoOutputMode output_mode);
  void CloseExt(bool should_pause_video);
  void OnLeavingPictureInPictureExt(bool should_pause_video);
  void OnPictureInPictureStateChanged(const MediaPlayerId& id,
                                      uint32_t state,
                                      int32_t width,
                                      int32_t height);
  void WebContentsDestroyedExt();
  PipNativeWindowBindResult BindPipNativeWindowExt(
      void* native_window,
      int32_t* session_widget_id);
  void SetPipOutputModeExt(const MediaPlayerId& player_id,
                           blink::mojom::PipVideoOutputMode output_mode);
  blink::mojom::PipVideoOutputMode GetPipOutputModeExt() const;
  void DetachPipSurfaceExt();
  void ReassertPipContentGeometryExt(const char* reason);
  void CachePipNativeWindowExt(void* native_window);
  void ReleasePipNativeWindowCacheExt();
  void BindDecoderSurfaceForPipPlayerExt();
  void ArmDeferredReplaceOverlayBind();
  void OnPipDecoderSurfaceReleasedExt(const MediaPlayerId& player_id);
  // Called when the GPU hw video release event fires. Latches
  // the event when expected and resolves any armed wait.
  void OnHwVideoGpuReleaseExt();
  // Resolves an armed hw release wait. |primary_signal| distinguishes the GPU
  // event (INFO) from liveness fallbacks (WARNING).
  void ResolveHwReleaseWaitExt(const char* reason, bool primary_signal = false);
  // Shared deferred overlay bind; never binds on a closing window.
  void RunDeferredOverlayBind(const char* reason);
  std::optional<MediaPlayerId> GetActivePipPlayerIdExt();
  bool IsPipSurfaceWidgetIdExt(int32_t widget_id);
#endif

 protected:
  // Use VideoPictureInPictureWindowControllerImpl::GetOrCreateForWebContents()
  // to create an instance.
  explicit VideoPictureInPictureWindowControllerImpl(WebContents* web_contents);

 private:
  friend class WebContentsUserData<VideoPictureInPictureWindowControllerImpl>;

  // Recompute the playback state and update the window accordingly.
  void UpdatePlaybackState();

  void UpdateMediaPosition();

  // Signal to the media player that |this| is leaving Picture-in-Picture mode.
  void OnLeavingPictureInPicture(bool should_pause_video);

  // Internal method to set the states after the window was closed, whether via
  // the system or by the browser.
  void CloseInternal(bool should_pause_video);

  // Shows or hides the play/pause button.
  void UpdatePlayPauseButtonVisibility();

  // Play/pause button should be visible if Media Session actions "play" and
  // "pause" are both handled by the website or if
  // always_hide_play_pause_button_ is false.
  bool ShouldShowPlayPauseButton();

  // Shows or hides the button for hiding the picture-in-picture window.
  void UpdateHidePictureInPictureButtonVisibility();

  // Returns the web_contents() as a WebContentsImpl*.
  WebContentsImpl* GetWebContentsImpl();

  // Returns true if the player is active after this call.
  bool PlayInternal();

  // Returns true if the player is active after this call.
  bool PauseInternal();

  const std::optional<media_session::MediaPosition>& GetEffectiveMediaPosition()
      const;

  std::unique_ptr<VideoOverlayWindow> window_;

  viz::SurfaceId surface_id_;

  // Used to show/hide some actions in Picture-in-Picture window. These are set
  // to true when website handles some Media Session actions.
  bool media_session_action_play_handled_ = false;
  bool media_session_action_pause_handled_ = false;
  bool media_session_action_skip_ad_handled_ = false;
  bool media_session_action_next_track_handled_ = false;
  bool media_session_action_previous_track_handled_ = false;
  bool media_session_action_toggle_microphone_handled_ = false;
  bool media_session_action_toggle_camera_handled_ = false;
  bool media_session_action_hang_up_handled_ = false;
  bool media_session_action_previous_slide_handled_ = false;
  bool media_session_action_next_slide_handled_ = false;
  bool media_session_action_seek_to_handled_ = false;

  // Tracks the current microphone state.
  bool microphone_muted_ = false;

  // Tracks the current camera state.
  bool camera_turned_on_ = false;

  // Used to hide play/pause button if video is a MediaStream or has infinite
  // duration. Play/pause button visibility can be overridden by the Media
  // Session API in UpdatePlayPauseButtonVisibility().
  bool always_show_play_pause_button_ = false;

  // Session currently associated with the Picture-in-Picture window. The
  // session object makes the bridge with the renderer process by handling
  // requests and holding states such as the active player id.
  // The session will be nullptr when there is no active session.
  std::unique_ptr<PictureInPictureSession> active_session_;

#if BUILDFLAG(ARKWEB_PIP)
  // Prevents PictureInPictureSession::Shutdown() from re-entering CloseExt()
  // while the current close operation is still unwinding.
  bool is_closing_ext_ = false;
#endif

  // The media position info as last reported to us by MediaSessionImpl.
  std::optional<media_session::MediaPosition> media_session_media_position_;

  // The media position info as last reported to us by the
  // PictureInPictureSession.
  std::optional<media_session::MediaPosition> pip_session_media_position_;

  // The media metadata's source title as last reported to us by
  // MediaSessionImpl.
  std::u16string source_title_;

  // True if the last media_session::MediaPosition we received in
  // |MediaSessionPositionChanged()| was sent to |window_|. Used to track
  // whether we should send it again.
  bool window_received_media_position_ = false;

  std::vector<media_session::MediaImage> favicon_images_;

  // Coordinates of the video element in WebContents coordinates.
  gfx::Rect source_bounds_;

  // The origin of the initiator.
  std::optional<url::Origin> origin_;
#if BUILDFLAG(ARKWEB_PIP)
  MediaPlayerId pip_media_player_id_{GlobalRenderFrameHostId{0, 0}, 0};

  // Output mode for the active session as reported by the renderer.
  blink::mojom::PipVideoOutputMode pip_output_mode_ext_ =
      blink::mojom::PipVideoOutputMode::kDecoderSurface;
  // Non-owning raw handle to a system-managed OH native window. Kept as a
  // raw void* on purpose: raw_ptr<T>/MiraclePtr only protects
  // PartitionAlloc-managed objects (base/memory/raw_ptr.md excludes
  // pointers that can only point outside PartitionAlloc), while this object
  // lives in the window manager's native heap — its lifetime is the native
  // window refcount held under |pip_session_widget_id_| (see below).
  // Lifetime pairing: CachePipNativeWindowExt() stores the handle and
  // registers the reference under the session's tracker id;
  // ReleasePipNativeWindowCacheExt() removes the tracker id, drops the
  // reference and clears this handle. After a release the handle must not
  // be used: consumers resolve the window through |pip_session_widget_id_| instead.
  void* pip_native_window_cache_ = nullptr;
  int32_t pip_session_widget_id_ = -1;
  int32_t last_bound_surface_widget_id_ = -1;
  bool pip_decoder_bind_pending_ = false;

  // The player whose first (unprobed) decoder-mode update was deferred.
  // SupportVideoSurface() reports mode 0 before the decoder exists, so the
  // first update cannot be trusted. The second update is the capability
  // round: mode 0 triggers 0->0 handover rebind, mode 1 triggers migrate.
  std::optional<MediaPlayerId> pip_probe_player_;

  bool pip_replace_bind_pending_ = false;
  // The pending handover is a decoder rebind (decoder -> decoder replace)
  bool pip_replace_decoder_bind_pending_ = false;

  // Deferred overlay bind awaiting GPU hw release event. Exit states only
  // clear the wait; other states resolve only for a different player.
  bool pip_overlay_bind_await_hw_release_ = false;
  // Player current when the wait was armed; fallback gates compare against it.
  std::optional<MediaPlayerId> pip_hw_release_wait_player_;
  // Arm time, printed on resolve to distinguish fallback from missing signal.
  base::TimeTicks pip_hw_release_arm_time_;

  // A src switch was observed in decoder mode: the previous codec is dying
  // on the pip window. Armed before the GPU release can fire.
  bool pip_hw_release_expected_ = false;
  // Latched when the GPU release fires while expected; lets a late capability
  // round bind immediately. Reset on each new teardown expectation.
  bool pip_hw_release_observed_ = false;

  // The player that actually holds the decoder-surface binding.
  std::optional<MediaPlayerId> pip_decoder_bound_player_id_;

#endif

  // Callback to notify the observers about the video PiP window creation event.
  base::OnceClosure on_window_created_notify_observers_callback_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();

#if BUILDFLAG(ARKWEB_PIP)
  base::WeakPtrFactory<VideoPictureInPictureWindowControllerImpl> weak_factory_{
      this};
#endif  // BUILDFLAG(ARKWEB_PIP)
};

}  // namespace content

#endif  // CONTENT_BROWSER_PICTURE_IN_PICTURE_VIDEO_PICTURE_IN_PICTURE_WINDOW_CONTROLLER_IMPL_H_
