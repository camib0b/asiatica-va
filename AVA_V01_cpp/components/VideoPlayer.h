#pragma once

#include "../ui/QtPtr.h"

#include <QGraphicsView>
#include <QMediaPlayer>
#include <QString>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>

class QAudioOutput;
class QGraphicsScene;
class QGraphicsVideoItem;
class QGraphicsView;
class QVideoSink;
class QMediaDevices;
class QAction;
class QHideEvent;
class QMoveEvent;
class QPropertyAnimation;
class QShowEvent;
class QTimer;
class VideoControlsBar;
class TimelineBar;
class TelestrationSurface;

namespace Telestration {
class Session;
}

class VideoPlayer final : public QWidget {
  Q_OBJECT

public:
  explicit VideoPlayer(QWidget* parent = nullptr);
  ~VideoPlayer() override;

  void loadVideoFromFile(const QString& filePath);
  /// Stop playback and drop the open file so its directory can be deleted.
  void releaseLoadedMedia();
  /// Local path currently assigned to the player. Empty when nothing is loaded.
  QString activeMediaFilePath() const;
  /// The picture widget. Drawings share its graphics scene; the toast tracks this frame.
  QWidget* videoFrame() const { return videoView_; }
  /// Sink the scrub gate watches. This is the graphics video item's sink.
  QVideoSink* videoSink() const;
  VideoControlsBar* controlsBar() const { return videoControlsBar_; }
  TimelineBar* timelineBar() const { return videoTimelineBar_; }

  qint64 currentPositionMs() const;
  /// Timeline target while the coach is scrubbing or a seek has not landed.
  /// The player position the rest of the time.
  qint64 positionShownForTaggingMs() const;
  qint64 durationMs() const;
  void seekToMs(qint64 posMs);

  void setControlsVisible(bool visible);
  void setControlsEnabled(bool enabled);
  void setPlaybackKeyboardShortcutsEnabled(bool enabled);
  void setPlaybackShortcutFocusGate(bool allowed);

  /// True when keyboard shortcuts should drive playback (media loaded and not temporarily disabled).
  bool isMediaKeyboardControlActive() const {
    return mediaControlsEnabled_ && playbackKeyboardShortcutsEnabled_;
  }

  bool isPlaying() const;
  /// True when a video is loaded and transport commands can run.
  bool hasPlayableMedia() const { return mediaControlsEnabled_; }

  /// Play/pause with the same visual feedback as the controls bar (used when shortcuts are handled outside this widget).
  void togglePlayPauseWithControlFlash();
  /// Same seek steps as Left / Right and Shift+Left / Shift+Right.
  void seekSmallBackwardWithControlFlash();
  void seekSmallForwardWithControlFlash();
  void seekBigBackwardWithControlFlash();
  void seekBigForwardWithControlFlash();
  /// Start / stop playback from outside with the same feedback as a controls-bar button press
  /// (used by presentation mode when hopping between clips and when a clip reaches its lag end).
  void playWithControlFlash();
  void pauseWithControlFlash();
  void playbackSlowerWithControlFlash();
  void playbackFasterWithControlFlash();
  void playbackResetSpeedWithControlFlash();
  void toggleMuteWithControlFlash();

  void setTelestrationSession(Telestration::Session* session);
  void setDrawingTagResolver(std::function<std::optional<quint64>(qint64 positionMs)> resolver);
  /// Presenting shows a drawing for its hold by freezing. Other modes keep playing.
  void setPresentationDrawingsActive(bool active);
  /// Non-zero forces that drawing on screen for the presentation hold.
  void setForcedVisibleDrawingId(quint64 drawingId);

signals:
  void videoClosed();
  void positionChangedMs(qint64 positionMs);
  void durationChangedMs(qint64 durationMs);
  void muteStateChanged(bool muted);
  void muteToolbarFlashRequested();
  /// Backend reached a settled status after a load, a clear, or a failure.
  void playbackMediaSettled();

private slots:
  void onPlayClicked();
  void onPauseClicked();
  void onPlaybackRateRequested(double rate);
  void onMuteToggled(bool muted);
  void onTogglePlayPause();
  void onSeekSmallBackward();
  void onSeekSmallForward();
  void onSeekBigBackward();
  void onSeekBigForward();
  void onMediaStatusChanged(QMediaPlayer::MediaStatus status);
  void onAudioOutputsChanged();

protected:
  bool eventFilter(QObject* obj, QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void moveEvent(QMoveEvent* event) override;
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;
  void enterEvent(QEnterEvent* event) override;
  void leaveEvent(QEvent* event) override;

private:
  void buildUi();
  void wireSignals();
  void buildKeyboardShortcuts();
  void updatePlaybackShortcutActionStates();
  void revealControls();
  void startControlsIdleTimer();
  /// Start the idle hide without asking whether the pointer is still inside.
  /// Leave means it is not; underMouse() can still be set from the drag.
  void armControlsIdleTimer();
  void hideControlsOverlay();
  void updateControlsOverlayGeometry();
  void layoutVideoPicture();
  void setupControlsOverlay();
  void applyControlsOverlayOpacity(qreal opacity);
  void raiseControlsOverlay();
  bool isPointerOverControlsBar() const;
  void installWindowMoveTracking();

  void seekByMs(qint64 deltaMs);
  void enqueueScrubSeek(qint64 positionMs);
  void issueScrubSeek(qint64 positionMs);
  void finishScrubSeekInFlight();
  void schedulePendingScrubSeek();
  void resumeScrubPlaybackIfRequested();
  void cancelScrubSeekGate();
  void noteScrubSeekPosition(qint64 positionMs);
  void noteScrubSeekFrame(qint64 frameStartUs);
  void applyPlaybackRate(double rate);
  void setPlaybackRateAndPlay(double rate);
  void setupPlaybackReliabilityHooks();
  void updateStallMonitorForPlaybackState(QMediaPlayer::PlaybackState state);
  void onPlaybackStallTimeout();
  void recoverFromPlaybackBackendError(QMediaPlayer::Error error);
  void resetPlaybackStallWatchdog();
  void nudgePlaybackAfterBackendStall();
  void reloadCurrentMediaFromDisk();
  /// Force the AVFoundation/QMediaPlayer pipeline to be rebuilt, restoring the supplied
  /// position, playback rate, and playing state. Used by stall recovery and macOS sleep/wake recovery.
  void reloadCurrentMediaFromDisk(qint64 resumePositionMs, double rate, bool resumePlaying);
  void setMediaSourceFromPath(const QString& sourcePath,
                              qint64 resumePositionMs,
                              double rate,
                              bool resumePlaying);
  void finalizePendingMediaSession();

  struct PendingMediaSession {
    bool active = false;
    qint64 resumePositionMs = 0;
    double playbackRate = 1.0;
    bool resumePlaying = false;
  };

  // macOS sleep/wake recovery: AVFoundation tears down its decode/audio pipeline on system
  // sleep and `QMediaPlayer` cannot recover on its own, so we capture state on will-sleep
  // and force a clean source reload on did-wake.
  void registerSystemPowerObservers();
  void unregisterSystemPowerObservers();
  void onSystemWillSleep();
  void onSystemDidWake();
  static void systemWillSleepCallback(void* context);
  static void systemDidWakeCallback(void* context);

  QMediaPlayer* player_ = nullptr;
  QAudioOutput* audioOutput_ = nullptr;
  QMediaDevices* mediaDevices_ = nullptr;

  VideoControlsBar* videoControlsBar_ = nullptr;
  TimelineBar* videoTimelineBar_ = nullptr;
  QGraphicsView* videoView_ = nullptr;
  QGraphicsScene* videoScene_ = nullptr;
  QGraphicsVideoItem* videoItem_ = nullptr;
  QWidget* videoViewport_ = nullptr;
  TelestrationSurface* telestrationSurface_ = nullptr;

  // Application-wide playback shortcuts live on VideoPlayer so they stay active while the
  // overlay tool window is faded out or hidden.
  std::unique_ptr<QAction, QtParentDeleter> seekSmallBackAction_;
  std::unique_ptr<QAction, QtParentDeleter> seekSmallForwardAction_;
  std::unique_ptr<QAction, QtParentDeleter> seekBigBackAction_;
  std::unique_ptr<QAction, QtParentDeleter> seekBigForwardAction_;
  std::unique_ptr<QAction, QtParentDeleter> togglePlayPauseAction_;
  std::unique_ptr<QAction, QtParentDeleter> slowerPlaybackAction_;
  std::unique_ptr<QAction, QtParentDeleter> fasterPlaybackAction_;
  std::unique_ptr<QAction, QtParentDeleter> resetSpeedAction_;
  std::unique_ptr<QAction, QtParentDeleter> muteToggleAction_;

  bool mediaControlsEnabled_ = false;
  bool playbackKeyboardShortcutsEnabled_ = true;
  bool playbackShortcutFocusGate_ = false;
  bool controlsChromeEnabled_ = false;
  qreal controlsOverlayOpacity_ = 0.85;
  /// True from speedDragStarted until the matching speedDragFinished.
  /// Leave must not arm the idle hide while a drag is still open.
  bool speedInteractionOpen_ = false;

  // Settings or constants:
  double playbackRate_ = 1.0;
  bool wasPlayingBeforeScrub_ = false;

  // Live scrub seeks are serialized. Only the newest target is kept, and the
  // next setPosition waits until the in-flight seek presents or times out.
  bool scrubSeekInFlight_ = false;
  bool scrubSeekWatchingForFrame_ = false;
  bool scrubResumePlayback_ = false;
  bool scrubSeekIssuePosted_ = false;
  qint64 scrubSeekInFlightTargetMs_ = -1;
  qint64 scrubSeekPendingMs_ = -1;
  qint64 scrubSeekPositionAtIssueMs_ = -1;
  qint64 scrubSeekFrameStartAtIssueUs_ = -1;
  QTimer* scrubSeekTimeoutTimer_ = nullptr;

  QTimer* playbackStallTimer_ = nullptr;
  QTimer* controlsIdleTimer_ = nullptr;
  QPropertyAnimation* controlsFadeAnimation_ = nullptr;
  QWidget* overlayPositionHost_ = nullptr;
  PendingMediaSession pendingMediaSession_;
  QString loadedSourcePath_;
  qint64 lastStallCheckPositionMs_ = -1;
  int consecutivePlaybackStallTicks_ = 0;
  bool userRequestedPlaying_ = false;
  int pipelineReloadsWithoutProgress_ = 0;

  // State snapshot captured on will-sleep so did-wake can restore it after rebuilding the pipeline.
  bool sleepRecoveryPending_ = false;
  bool sleepRecoveryWasPlaying_ = false;
  qint64 sleepRecoveryPositionMs_ = 0;
  double sleepRecoveryRate_ = 1.0;
};
