// Copyright 2014 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_BROWSER_MEDIA_MEDIA_WEB_CONTENTS_OBSERVER_H_
#define CONTENT_BROWSER_MEDIA_MEDIA_WEB_CONTENTS_OBSERVER_H_

#include <stdint.h>

#include <map>
#include <memory>
#include <optional>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "build/build_config.h"
#include "content/browser/media/audio_stream_monitor.h"
#include "content/browser/media/media_devices_util.h"
#include "content/browser/media/media_power_experiment_manager.h"
#include "content/browser/media/session/media_session_controllers_manager.h"
#include "content/common/content_export.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/media_player_id.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents_observer.h"
#include "media/base/use_after_free_checker.h"
#include "media/mojo/mojom/media_player.mojom.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/associated_receiver_set.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"
#include "mojo/public/cpp/bindings/pending_associated_remote.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/device/public/mojom/wake_lock.mojom.h"
#include "arkweb/build/features/features.h"

#if BUILDFLAG(IS_ANDROID)
#include "ui/android/view_android.h"
#endif  // BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(ARKWEB_MEDIA_CAST)
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_entry.h"
#endif // BUILDFLAG(ARKWEB_MEDIA_CAST)

namespace blink {
enum class WebFullscreenVideoStatus;
}  // namespace blink

namespace media {
enum class MediaContentType;
}  // namespace media

namespace media_session {
struct MediaPosition;
}  // namespace media_session

namespace gfx {
class Size;
}  // namespace gfx

namespace content {

#if BUILDFLAG(ARKWEB_PIP)
enum PictureInPictureState {
  PIP_STATE_ENTER = 0,
  PIP_STATE_EXIT,
  PIP_STATE_PLAY,
  PIP_STATE_PAUSE,
  PIP_STATE_FAST_FORWARD,
  PIP_STATE_FAST_BACKWARD,
  PIP_STATE_RESTORE,
  PIP_STATE_HLS_ENTER,
  PIP_STATE_HLS_EXIT,
  PIP_STATE_RESIZE,
  PIP_STATE_NONE,
  PIP_STATE_UPDATE_SURFACE,
  PIP_STATE_PAGE_CLOSE,
};
#endif

class AudibleMetrics;
class WebContentsImpl;

#if BUILDFLAG(ARKWEB_VIDEO_ASSISTANT)
class MediaPlayerListener;
#endif // ARKWEB_VIDEO_ASSISTANT

// Used to authorize a frame to bypass the browser's audio service for
// audibility, when using `MediaFoundationRenderer`. This is stored as
// `DocumentUserData` on the `RenderFrameHost`. The authorization is now tied to
// a specific player instance and is no longer document-wide for the lifetime of
// the document.
class CONTENT_EXPORT AudibilityBypassTracker
    : public DocumentUserData<AudibilityBypassTracker> {
 public:
  ~AudibilityBypassTracker() override;

  using ScopedGrant = base::ScopedClosureRunner;

  static ScopedGrant AddGrant(RenderFrameHost* rfh);
  static bool ClaimGrant(const MediaPlayerId& id);
  static void ReleaseGrant(const MediaPlayerId& id);

 private:
  friend class DocumentUserData<AudibilityBypassTracker>;
  explicit AudibilityBypassTracker(RenderFrameHost* rfh);
  DOCUMENT_USER_DATA_KEY_DECL();

  static void RevokeGrant(GlobalRenderFrameHostId rfh_id, int grant_id);

  int next_grant_id_ = 0;
  base::flat_set<int> pending_grants_;
  base::flat_map<MediaPlayerId, int> active_grants_;
};

// This class manages all RenderFrame based media related managers at the
// browser side. It receives IPC messages from media RenderFrameObservers and
// forwards them to the corresponding managers. The managers are responsible
// for sending IPCs back to the RenderFrameObservers at the render side.
class CONTENT_EXPORT MediaWebContentsObserver
    : public WebContentsObserver,
      public media::mojom::MediaPlayerObserverClient {
 public:
  explicit MediaWebContentsObserver(WebContentsImpl* web_contents);

  MediaWebContentsObserver(const MediaWebContentsObserver&) = delete;
  MediaWebContentsObserver& operator=(const MediaWebContentsObserver&) = delete;

  ~MediaWebContentsObserver() override;

  // Called by WebContentsImpl when the audible state may have changed.
  void MaybeUpdateAudibleState();

  // Called by WebContentsImpl to know if an active player is effectively
  // fullscreen. That means that the video is either fullscreen or it is the
  // content of a fullscreen page (in other words, a fullscreen video with
  // custom controls).
  // It should only be called while the WebContents is fullscreen.
  bool HasActiveEffectivelyFullscreenVideo() const;

  // Called by WebContentsImpl to know if Picture-in-Picture can be triggered
  // for the current active effectively fullscreen player.
  // It should only be called while the WebContents is fullscreen.
  bool IsPictureInPictureAllowedForFullscreenVideo() const;

  // Gets the MediaPlayerId of the fullscreen video if it exists.
  const std::optional<MediaPlayerId>& GetFullscreenVideoMediaPlayerId() const;

  // WebContentsObserver implementation.
  void WebContentsDestroyed() override;
  void RenderFrameDeleted(RenderFrameHost* render_frame_host) override;
  void DidUpdateAudioMutingState(bool muted) override;

#if BUILDFLAG(ARKWEB_MEDIA_POLICY)
    // Set whether to the HTML play can be used to control media
  void SetHtmlPlayEnabled(bool enabled) override;
#endif // BUILDFLAG(ARKWEB_MEDIA_POLICY)
  void DidStartNavigation(NavigationHandle* navigation_handle) override;
  void RenderFrameHostChanged(RenderFrameHost* old_host,
                              RenderFrameHost* new_host) override;

  // Called when entering/leaving Picture-in-Picture for the given media player.
  void OnPictureInPictureStateChanged(const MediaPlayerId& player_id,
                                      bool is_picture_in_picture);

  // Called when an audibility bypass grant is revoked.
  void OnAudibilityBypassRevoked(const MediaPlayerId& id);

  // MediaPlayerObserverClient implementation.
  void GetHasPlayedBefore(GetHasPlayedBeforeCallback callback) override;

  void BindMediaPlayerObserverClient(
      mojo::PendingReceiver<media::mojom::MediaPlayerObserverClient>
          pending_receiver);

  // TODO(zqzhang): this method is temporarily in MediaWebContentsObserver as
  // the effectively fullscreen video code is also here. We need to consider
  // merging the logic of effectively fullscreen, hiding media controls and
  // fullscreening video element to the same place.
  void RequestPersistentVideo(bool value);

  // Returns the number of active players with video content.
  int GetCurrentlyPlayingVideoCount() const;

  // Returns whether or not the given player id is active.
  bool IsPlayerActive(const MediaPlayerId& player_id) const;

  bool has_audio_wake_lock_for_testing() const {
    return has_audio_wake_lock_for_testing_;
  }

  void SetAudibleMetricsForTest(AudibleMetrics* audible_metrics) {
    audible_metrics_ = audible_metrics;
  }

  // Returns whether or not to be able to use the MediaPlayer mojo interface.
  bool IsMediaPlayerRemoteAvailable(const MediaPlayerId& player_id);

  // Return an already bound mojo Remote for the MediaPlayer mojo interface. It
  // is an error to call this method if no MediaPlayer with |player_id| exists.
  mojo::AssociatedRemote<media::mojom::MediaPlayer>& GetMediaPlayerRemote(
      const MediaPlayerId& player_id);

#if BUILDFLAG(ARKWEB_MEDIA_POLICY)
  bool IsPlayerIdInMediaPlayerRemotesMap(const MediaPlayerId& player_id);
#endif // BUILDFLAG(ARKWEB_MEDIA_POLICY)

  // Creates a new MediaPlayerObserverHostImpl associated to |player_id| if
  // needed, and then passes |player_receiver| to it to establish a
  // communication channel.
  void BindMediaPlayerHost(
      GlobalRenderFrameHostId frame_routing_id,
      mojo::PendingAssociatedReceiver<media::mojom::MediaPlayerHost>
          player_receiver);

  // Called by the WebContents when a tab has been closed but may still be
  // available for "undo" -- indicates that all media players (even audio only
  // players typically allowed background audio) bound to this WebContents must
  // be suspended.
  void SuspendAllMediaPlayers();

#if BUILDFLAG(ARKWEB_CUSTOM_VIDEO_PLAYER)
  void RequestEnterFullscreen(const MediaPlayerId& player_id);
  void RequestExitFullscreen(const MediaPlayerId& player_id);
#endif // ARKWEB_CUSTOM_VIDEO_PLAYER
#if BUILDFLAG(ARKWEB_VIDEO_ASSISTANT)
  bool IsMediaPlaying(const MediaPlayerId& player_id);
  void SetPlaybackRate(double playback_rate, const MediaPlayerId& player_id);
  void RequestFullScreen(bool enable, const MediaPlayerId& player_id);
  void RequestDownloadUrl(const MediaPlayerId& player_id);
  void HidePlaybackSpeedList(const MediaPlayerId& player_id);
  void SetVolume(double volume, const MediaPlayerId& player_id);
  double GetVolume(const MediaPlayerId& player_id);
  void RequestAVCastStarted(bool enable, const MediaPlayerId& player_id);
#endif  // ARKWEB_VIDEO_ASSISTANT

#if BUILDFLAG(ARKWEB_PIP)
  MediaPlayerId GetMediaPlayerId(
    int delegate_id, int child_id, int frame_routing_id, bool& status);
#endif

#if BUILDFLAG(ARKWEB_MEDIA_CAST)
    void DidFinishNavigation(NavigationHandle* navigation_handle) override;
    void NotifyRemoteExitFullScreen();
#endif // BUILDFLAG(ARKWEB_MEDIA_CAST)
 protected:
  MediaSessionControllersManager* session_controllers_manager() {
    return session_controllers_manager_.get();
  }

 private:
  class PlayerInfo;
  using PlayerInfoMap =
      base::flat_map<MediaPlayerId, std::unique_ptr<PlayerInfo>>;

  // Helper class providing a per-RenderFrame object implementing the only
  // method of the media::mojom::MediaPlayerHost mojo interface, to provide the
  // renderer process with a way to notify the browser when a new MediaPlayer
  // has been created, so that a communication channel can be established.
  class MediaPlayerHostImpl : public media::mojom::MediaPlayerHost {
   public:
    MediaPlayerHostImpl(GlobalRenderFrameHostId frame_routing_id,
                        MediaWebContentsObserver* media_web_contents_observer);
    ~MediaPlayerHostImpl() override;

    // Used to bind receivers via the BrowserInterfaceBroker.
    void AddMediaPlayerHostReceiver(
        mojo::PendingAssociatedReceiver<media::mojom::MediaPlayerHost>
            receiver);

    // media::mojom::MediaPlayerHost implementation.
    void OnMediaPlayerAdded(
        mojo::PendingAssociatedRemote<media::mojom::MediaPlayer> media_player,
        mojo::PendingAssociatedReceiver<media::mojom::MediaPlayerObserver>
            media_player_observer,
        int32_t player_id) override;
#if BUILDFLAG(ARKWEB_VIDEO_ASSISTANT)
    void RequestVideoAssistantConfig(
        RequestVideoAssistantConfigCallback callback) override;
#endif // ARKWEB_VIDEO_ASSISTANT

   private:
    GlobalRenderFrameHostId frame_routing_id_;
    raw_ptr<MediaWebContentsObserver> media_web_contents_observer_;
    mojo::AssociatedReceiverSet<media::mojom::MediaPlayerHost> receivers_;
  };

  // Helper class providing a per-MediaPlayerId object implementing the
  // media::mojom::MediaPlayerObserver mojo interface.
  class MediaPlayerObserverHostImpl : public media::mojom::MediaPlayerObserver {
   public:
    MediaPlayerObserverHostImpl(
        const MediaPlayerId& media_player_id,
        MediaWebContentsObserver* media_web_contents_observer);
    ~MediaPlayerObserverHostImpl() override;

    // Used to bind the receiver via the BrowserInterfaceBroker.
    void BindMediaPlayerObserverReceiver(
        mojo::PendingAssociatedReceiver<media::mojom::MediaPlayerObserver>
            media_player_observer);

    // media::mojom::MediaPlayerObserver implementation.
    void OnMediaPlaying() override;
    void OnMediaPaused(bool stream_ended) override;
#if BUILDFLAG(ARKWEB_ACTIVITY_STATE)
    void OnMediaPlayerGone() override;
#endif
    void OnMutedStatusChanged(bool muted) override;
    void OnMediaMetadataChanged(
        bool has_audio,
        bool has_video,
        media::MediaContentType media_content_type) override;

#if BUILDFLAG(ARKWEB_MEDIA_AVSESSION)
    void OnEndAVSession(bool is_hidden) override;
#endif // ARKWEB_MEDIA_AVSESSION

    void OnMediaPositionStateChanged(
        const media_session::MediaPosition& media_position) override;
    void OnMediaEffectivelyFullscreenChanged(
        blink::WebFullscreenVideoStatus status) override;
    void OnMediaSizeChanged(const ::gfx::Size& size) override;
    void OnPictureInPictureAvailabilityChanged(bool available) override;
    void OnAudioOutputSinkChanged(const std::string& hashed_device_id) override;
    void OnUseAudioServiceChanged(bool uses_audio_service) override;
    void OnAudioOutputSinkChangingDisabled() override;
    void OnRemotePlaybackMetadataChange(
        media_session::mojom::RemotePlaybackMetadataPtr
            remote_playback_metadata) override;
    void OnVideoVisibilityChanged(bool meets_visibility_threshold) override;
    void NotifyAudioStreamMonitorIfNeeded();
    void OnVideoFrameAvailabilityChanged(bool available) override;

#if BUILDFLAG(ARKWEB_CUSTOM_VIDEO_PLAYER)
    void UpdateLayerRect(const gfx::Rect& rect) override;
    void FullscreenChanged(bool is_fullscreen) override;
#endif // ARKWEB_CUSTOM_VIDEO_PLAYER

#if BUILDFLAG(ARKWEB_MEDIA_AVSESSION)
    void OnGetMediaTitle(const std::string& data) override;
    void OnGetVideoPoster(const std::string& data) override;
    void OnInitMediaTitle() override;
    void OnInitVideoPoster() override;
#endif // ARKWEB_MEDIA_AVSESSION
#if BUILDFLAG(ARKWEB_VIDEO_ASSISTANT)
    void OnVideoPlaying(
        media::mojom::VideoAttributesForVASTPtr video_attributes) override;
    void OnUpdateVideoAttributes(
        media::mojom::VideoAttributesForVASTPtr video_attributes) override;
    void OnVideoDestroyed() override;
    void OnFullScreenOverlayEnter(
        media::mojom::MediaInfoForVASTPtr media_info) override;
    void OnAVCastStarted(
        media::mojom::MediaInfoForVASTPtr media_info) override;

    void UpdatePlayStateOverlay(uint32_t playState) override;
    void MutedChangedOverlay(bool muted) override;
    void PlaybackRateChangedOverlay(double playback_rate) override;

    void DurationChangedOverlay(double duration) override;
    void TimeUpdateOverlay(double current_time) override;
    void BufferedEndTimeChangedOverlay(double buffered_end_time) override;
    void EndedOverlay() override;

    void FullscreenChangedOverlay(bool fullscreen) override;
    void SeekingOverlay() override;
    void SeekingFinishedOverlay() override;
    void ErrorOverlay(int32_t error_code, const std::string& error_msg) override;
    void VideoSizeChangedOverlay(int32_t width, int32_t height) override;
    void FullscreenOverlayChanged(
        bool fullscreen_overlay, const std::string& decoder_name) override;
    void OnVolumeChanged(double volume) override;
#endif  // ARKWEB_VIDEO_ASSISTANT

#if BUILDFLAG(ARKWEB_CUSTOM_VIDEO_PLAYER) || BUILDFLAG(ARKWEB_VIDEO_ASSISTANT)
    bool IsWebContentsAvailable();
#endif

#if BUILDFLAG(ARKWEB_FULLSCREEN_VIDEO_OVERLAY)
    bool IsFullscreenVideoOverlayEnabled();
#endif

#if BUILDFLAG(ARKWEB_PIP)
    void OnPictureInPictureStateChanged(
        uint32_t state, int32_t width, int32_t height) override;
#endif

#if BUILDFLAG(ARKWEB_MEDIA_CAST)
    void OnMediaCastEnter() override;
    void OnNotifyMeidaCastUri(const std::string& media_uri) override;
    void HandleStopMediaCast() override;
    void UpdateRemotePlayState(bool is_playing) override;
    void UpdateRemotePlayPosition(int64_t position) override;
    void SetPauseByAvcast(bool pause_avcast) override;
#endif // BUILDFLAG(ARKWEB_MEDIA_CAST)
   private:
    PlayerInfo* GetPlayerInfo();

    void OnReceivedMediaDeviceSalt(
        const std::string& hashed_device_id,
        const content::MediaDeviceSaltAndOrigin& salt_and_origin);
    void OnReceivedTranslatedDeviceId(
        const std::optional<std::string>& translated_id);

    const MediaPlayerId media_player_id_;
    const raw_ptr<MediaWebContentsObserver> media_web_contents_observer_;

    mojo::AssociatedReceiver<media::mojom::MediaPlayerObserver>
        media_player_observer_receiver_{this};

    // Helps monitor audio stream when not using AudioService.
    bool uses_audio_service_ = true;
    std::unique_ptr<AudioStreamMonitor::AudibleClientRegistration>
        audio_client_registration_;

#if BUILDFLAG(ARKWEB_VIDEO_ASSISTANT)
    std::unique_ptr<MediaPlayerListener> media_player_listener_;
#endif // ARKWEB_VIDEO_ASSISTANT

    base::WeakPtrFactory<MediaPlayerObserverHostImpl> weak_factory_{this};
  };

  using MediaPlayerHostImplMap =
      base::flat_map<GlobalRenderFrameHostId,
                     std::unique_ptr<MediaPlayerHostImpl>>;
  using MediaPlayerObserverHostImplMap =
      base::flat_map<MediaPlayerId,
                     std::unique_ptr<MediaPlayerObserverHostImpl>>;
  using MediaPlayerRemotesMap =
      base::flat_map<MediaPlayerId,
                     mojo::AssociatedRemote<media::mojom::MediaPlayer>>;

  // Communicates with the MediaSessionControllersManager to find or create (if
  // needed) a MediaSessionController identified by |player_id|, in order to
  // bind its mojo remote for media::mojom::MediaPlayer.
  void OnMediaPlayerAdded(
      mojo::PendingAssociatedRemote<media::mojom::MediaPlayer> player_remote,
      mojo::PendingAssociatedReceiver<media::mojom::MediaPlayerObserver>
          media_player_observer,
      MediaPlayerId player_id);

  // Returns the PlayerInfo associated with |id|, or nullptr if no such
  // PlayerInfo exists.
  PlayerInfo* GetPlayerInfo(const MediaPlayerId& id) const;

  void OnMediaMetadataChanged(const MediaPlayerId& player_id,
                              bool has_audio,
                              bool has_video,
                              media::MediaContentType media_content_type);

  void OnMediaEffectivelyFullscreenChanged(
      const MediaPlayerId& player_id,
      blink::WebFullscreenVideoStatus fullscreen_status);
  void OnMediaPlaying();
  void OnAudioOutputSinkChangedWithRawDeviceId(
      const MediaPlayerId& player_id,
      const std::string& raw_device_id);
  void OnRemotePlaybackMetadataChange(
      const MediaPlayerId& player_id,
      media_session::mojom::RemotePlaybackMetadataPtr remote_playback_metadata);

  // Used to notify when the renderer -> browser mojo connection via the
  // interface media::mojom::MediaPlayerObserver gets disconnected.
  void OnMediaPlayerObserverDisconnected(const MediaPlayerId& player_id);

  device::mojom::WakeLock* GetAudioWakeLock();

  // WakeLock related methods for audio and video.
  void LockAudio();
  void CancelAudioLock();
  void UpdateVideoLock();

  // Convenience method that casts web_contents() to a WebContentsImpl*.
  WebContentsImpl* web_contents_impl() const;

  // Notify |id| about |is_starting|.  Note that |id| might no longer be in the
  // active players list, which is fine.
  void OnExperimentStateChanged(MediaPlayerId id, bool is_starting);

  // Return a weak pointer to |this| that's local to |render_frame_host|, in the
  // sense that we can cancel all of the ptrs to one frame without cancelling
  // pointers for any of the others.
  base::WeakPtr<MediaWebContentsObserver> GetWeakPtrForFrame(
      RenderFrameHost* render_frame_host);

  // Helper class for recording audible metrics.
  raw_ptr<AudibleMetrics> audible_metrics_;

  // A boolean indicating whether media has played before.
  bool has_played_before_ = false;

  mojo::ReceiverSet<media::mojom::MediaPlayerObserverClient> receivers_;

  // Tracking variables and associated wake locks for media playback.
  PlayerInfoMap player_info_map_;
  mojo::Remote<device::mojom::WakeLock> audio_wake_lock_;
  std::optional<MediaPlayerId> fullscreen_player_;
  std::optional<bool> picture_in_picture_allowed_in_fullscreen_;
  bool has_audio_wake_lock_for_testing_ = false;

  std::unique_ptr<MediaSessionControllersManager> session_controllers_manager_;
  raw_ptr<MediaPowerExperimentManager> power_experiment_manager_ = nullptr;

  std::map<RenderFrameHost*,
           std::unique_ptr<base::WeakPtrFactory<MediaWebContentsObserver>>>
      per_frame_factory_;

  media::UseAfterFreeChecker use_after_free_checker_;

  MediaPlayerHostImplMap media_player_hosts_;
  MediaPlayerObserverHostImplMap media_player_observer_hosts_;

  // Map of remote endpoints for the media::mojom::MediaPlayer mojo interface,
  // indexed by MediaPlayerId.
  MediaPlayerRemotesMap media_player_remotes_;
};

}  // namespace content

#endif  // CONTENT_BROWSER_MEDIA_MEDIA_WEB_CONTENTS_OBSERVER_H_
