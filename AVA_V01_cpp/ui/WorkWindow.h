#pragma once

#include <QDate>
#include <QElapsedTimer>
#include <QWidget>
#include <QtGlobal>
#include <QString>
#include <QStringList>
#include <QBrush>
#include <QColor>
#include <QList>
#include <QModelIndex>
#include <QVector>

#include "../export/ExportSettingsDialog.h"
#include "../state/PresentationQueue.h"
#include "../state/VideoOpenStage.h"
#include "TagsTableModel.h"
#include "XmlEventMappingDialog.h"

#include <QPointer>

#include <memory>
#include <optional>

class QEvent;
class QLabel;
class QAction;
class QResizeEvent;
class QToolButton;
class QTableView;
class QHBoxLayout;
class QVBoxLayout;
class QStackedWidget;
class QSplitter;
class QTimer;
class QDialog;
class QTemporaryDir;

namespace EventCatalog {
enum class EventId : int;
}

class PlaybackVideoPreparer;
class VideoConcatenator;
class VideoPlayer;
class PlaybackTemporaryDirectoryController;
class NotesController;
class TagsTableController;
class PresentationPlaybackController;
class GameControls;
class TagToastOverlay;
class GameSetupWindow;
class StatsWindow;
class ClipTrimBar;
class PresentationPanel;
class ExportJobsBar;
class ModeToggleTrack;

#include "../state/EventLabelOverrides.h"
#include "../state/TagSession.h"
#include "../voice/VoiceCommandTarget.h"

namespace Telestration {
class Session;
}

class ExplicitStateMachineTest;
class VoiceCommandController;
class VoiceCommandBar;
class SpeechCommandEngine;

class WorkWindow final : public QWidget, public VoiceCommandTarget {
  Q_OBJECT

public:
  enum class Mode { Tagging, Analyzing, Presenting };

  /// Every real mode may move to every real mode, including staying put.
  /// An out-of-range value is refused.
  static bool isAllowedModeTransition(Mode from, Mode to);

  /// Video column floor. The player and the transport under it stay usable
  /// when the side panel is dragged as wide as it will go.
  static constexpr int kMinimumVideoColumnWidthPx = 420;
  /// Shared ceiling for the side column in every mode. Past this, buttons,
  /// filters, and the stats table stretch into empty space.
  static constexpr int kMaximumSidePanelWidthPx = 500;
  /// Kept so existing tagging-width checks read the same ceiling.
  static constexpr int kMaximumTaggingSidePanelWidthPx = kMaximumSidePanelWidthPx;

  /// Padding around the work surface. The XML drop ring stays inside this band
  /// on the top and sides, on the app background.
  static constexpr int kContentMarginPx = 12;

  explicit WorkWindow(QWidget* parent = nullptr);
  ~WorkWindow() override;

  void loadVideoFromFile(const QString& filePath);
  void showTeamSetupForVideo(const QString& filePath, const QStringList& sourceVideoPaths);
  void setTagSession(TagSession* session);
  void setExportDefaultDirectoryFromVideoPath(const QString& videoPath);
  void setConcatenatedVideoTemporaryDirectory(std::unique_ptr<QTemporaryDir> directory);
  void setPendingConcatenation(std::unique_ptr<VideoConcatenator> concatenator);
  void releaseTransientResources();
  Mode mode() const { return mode_; }
  VideoOpenStage::Stage workStage() const { return workStage_; }
  /// True while a committed video is on screen, including during replace.
  /// Preparing (no committed video yet) is false.
  bool hasOpenVideo() const {
    return workStage_ == VideoOpenStage::Stage::VideoOpen ||
           workStage_ == VideoOpenStage::Stage::Replacing;
  }
  /// XML import and presentation/XML export. False while preparing or replacing.
  bool videoImportAndExportAllowed() const {
    return VideoOpenStage::allowsXmlImportAndExport(workStage_);
  }
  void setMode(Mode mode);

signals:
  void videoClosed();
  void workStageChanged();
  void workModeChanged();

private slots:
  void onReplaceVideo();
  void onCloseVideo();
  void seekVideoToTagsTableRow(int row);
  void onTagSelectionChanged();
  void onDeleteSelectedTag();
  void onUndoLastTag();
  void onModeToggled();
  void showStatsOverlay();
  void onGameSetupConfirmed(const QString& filePath,
                            const QString& homeName, const QString& awayName,
                            const QString& homeColor, const QString& awayColor,
                            const QDate& gameDate,
                            const QString& homeAbbrev,
                            const QString& awayAbbrev);
  void onGameSetupCancelled();
  void onGameStartRequested();
  void onNextQuarterRequested();
  void onClipDurationSettings();
  void onEditGameControls();
  void onImportXml();
  void onExportXml();
  void onApplicationLanguageChanged();

  // Presentation mode
  void onPresentationSelectionChanged(const QVector<int>& tagSessionIndexes);
  void onPresentationClipActivated(int tagSessionIndex);
  void onPresentationLeadLagEdited(qint64 leadMs, qint64 lagMs);
  void onPresentationApplyLeadLagToAll(qint64 leadMs, qint64 lagMs);
  void onPresentationShowNotesToggled();
  void onPresentationExportRequested();
  void onPresentationExportClipRequested(int tagSessionIndex);
  void startPresentationExportForClips(const QVector<PresentationQueue::Clip>& clipsToExport);
  /// QSplitter::setSizes ignores child minimums and maximums, so the side
  /// column and the video column are clamped again after a drag, a window
  /// resize, or a programmatic setSizes.
  void enforceSidePanelWidthLimits();

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

private:
  bool exportXmlAndNotesBeforeReplace();
  void buildUi();
  void buildPresentationUi();
  void wireSignals();
  void applyUiStrings() const;
  void applyModeChrome();
  void applySidePanelCompressedWidth();

  /// Cycles Tagging → Analyzing → Presenting → Tagging (the M shortcut).
  static constexpr Mode nextModeInCycle(Mode current) {
    switch (current) {
      case Mode::Tagging: return Mode::Analyzing;
      case Mode::Analyzing: return Mode::Presenting;
      case Mode::Presenting: return Mode::Tagging;
    }
    return Mode::Tagging;
  }

  void disconnectTagSessionSignals();
  void applySessionTeamIdentity();
  void flashNewTagRow(quint64 tagId);
  void fadeNewTagFlash();
  void syncModeToggleChecks();

  /// Period and team for a tag that is about to be added. Computed from the
  /// session and GameControls; not stored.
  struct PendingTagPeriodAndTeam {
    QString period;
    TagSession::TeamSide team = TagSession::TeamSide::Unspecified;
  };
  PendingTagPeriodAndTeam pendingTagPeriodAndTeam() const;

  struct CapturedMainEvent {
    QString event;
    qint64 markMs = 0;
  };

  /// Wait keeps the video open. Cancel stops the export and drops partial files.
  bool confirmExportAllowsVideoRelease();
  void showXmlImportAdjustmentNotice(int adjustedCount);
  /// Drops concat/prep temps, resets session UI, and emits videoClosed().
  void abortVideoOpen(const QString& errorMessage);

  /// Whether Space and playback-speed keys should control the main video player (same rules for all).
  bool shouldDeliverPlaybackKeyboardToVideoPlayer(const QWidget* focusWidget) const;
  void onApplicationFocusWidgetChanged(QWidget* oldFocus, QWidget* newFocus);
  void refreshPlaybackShortcutFocusGate();
  void updateVideoMuteButton(bool muted) const;
  void setVideoMuteButtonEnabled(bool enabled);
  void flashVideoMuteButton();

  // buildUi pieces. Construction order matches the previous single function.
  QWidget* buildTopToolbar(QWidget* parent);
  void buildModeToggle(QWidget* topRow, QHBoxLayout* topLayout);
  void buildVideoToolbar(QHBoxLayout* topLayout);
  void buildVideoMuteButton(QHBoxLayout* videoControlsLayout);
  void buildVoiceCommandBar(QHBoxLayout* videoControlsLayout);
  void buildVideoSettingsMenu(QHBoxLayout* videoControlsLayout);
  void buildExportJobsBar(QVBoxLayout* rootLayout);
  void buildTaggingSideColumn();
  void buildTagsSection();
  void buildTagsHeaderRow(QVBoxLayout* tagsSectionLayout);
  void buildTagsFilterMenu();
  void buildTagsTable(QVBoxLayout* tagsSectionLayout);
  void buildGameControlsAndStatsWindow();
  void buildNotesColumn();
  void buildVideoStageColumn();
  void buildPresentationBanner(QVBoxLayout* videoColumnLayout);
  void buildWorkSideStack();
  void assembleWorkSplitters(QVBoxLayout* contentAreaLayout);
  void hideChromeUntilVideoOpens();

  // wireSignals pieces. Connection order matches the previous single function.
  void wireGameSetupSignals();
  void wireVideoChromeSignals();
  void wireGameControlsSignals();
  void wireTagsTableSignals();
  void wireModeToggleSignals();
  void wireNotesSignals();
  void wireTagsTableActionSignals();
  void installModeAndStatsShortcuts();
  void wireApplicationLanguageSignals();
  void wirePlaybackAndTemporaryDirectorySignals();
  void installTagEditShortcuts();
  void wireApplicationFocusSignals();
  void wirePresentationPanelSignals();
  void rememberCapturedMainEvent(const QString& mainEvent);
  void showTagSequenceStep(const QString& shortcutKey,
                           const QString& stepLabel,
                           const QColor& teamColor,
                           bool chainOpen,
                           bool startsChain,
                           EventCatalog::EventId stepEventId);
  void pushEventLabelOverridesToGameControls();
  /// Writes the open match when a video is open. A newer or unreadable session
  /// file is left on disk.
  void saveOpenMatchSession();
  /// Loads the session for matchSourcePaths_ after the video finishes opening.
  /// \p keepMetadata leaves the team names the setup form just confirmed.
  void restoreOpenedMatchSession(bool keepMetadata);
  /// Shows or hides the one-line notice for a session file that cannot be read.
  void showSessionFileWarning(bool show);
  void onEventLabelOverridesChanged();
  void dismissTagSequenceToast();
  void commitTagFromGameControls(const QString& mainEvent, const QString& followUpEvent);
  void seekVideoFromTagsTableIndex(const QModelIndex& index);
  void onTagsTableCurrentChanged(const QModelIndex& current, const QModelIndex& previous);
  void toggleVideoMuteFromToolbar();
  void cycleWorkMode();
  void onVideoPositionChanged(qint64 positionMs);
  void onVideoDurationChanged(qint64 durationMs);
  void refreshVoiceCommandAvailability();
  bool handleVoiceShortcutEvent(QEvent* event);
  void finishVoiceShortcutGesture();

  bool voiceCommandsAreAllowed() const override;
  bool taggingSurfaceIsActive() const override;
  bool playbackSurfaceIsActive() const override;
  bool playbackIsPlaying() const override;
  qint64 currentTaggingPositionMs() const override;
  qint64 currentHostTimeMs() const override;
  void setPendingVoiceMarkMs(qint64 markMs) override;
  void clearPendingVoiceMarkMs() override;
  EventLabelOverrides::Table labelOverrides() const override;
  bool followUpFlowIsOpen() const override;
  QStringList visibleFollowUpCanonicalNames() const override;
  bool activateMainEvent(EventCatalog::EventId eventId) override;
  bool activateFollowUp(const QString& canonicalName) override;
  bool activateStartGame() override;
  bool activateNextQuarter() override;
  bool cancelFollowUpFlow() override;
  bool play() override;
  bool pause() override;
  bool seekSmallBackward() override;
  bool seekSmallForward() override;
  bool seekBigBackward() override;
  bool seekBigForward() override;

  // Mode chrome. setMode and applyModeChrome stay the entry points.
  void updatePresentationChromeVisibility(bool isPresenting);
  void placeNotesColumnForMode(bool isTagging, bool isAnalyzing);
  void showModeSidePage(bool isTagging, bool isAnalyzing, bool isPresenting);
  void applyModeSizePolicies(bool isTagging, bool isAnalyzing, bool isPresenting);
  void placeSidePanelOnTheLeft();
  void applyVideoColumnFloor();
  int sidePanelFloorForCurrentMode() const;
  void syncSidePanelWidthLimits();
  void updateTagToastForMode(bool isTagging);
  void setModeToggleButtonsChecked();
  /// Video close or load while Presenting. Moves to Tagging through transitionMode,
  /// detaches the Tab filter, then applies chrome. setMode would flush notes and
  /// commit ModeExit first.
  void leavePresentingForVideoChange();
  /// Only writer of mode_.
  bool transitionMode(Mode mode);

  void bindTagSessionToSurfaces();
  void connectTagSessionSignals();
  void onTagSessionTagsChanged(quint64 addedTagId);
  void onTagSessionGameMetadataChanged();

  void finishOpeningVideo(const QString& filePath, const QString& playbackPath);

  struct VideoStageInput {
    QStringList pendingMatchSourcePaths;
    bool pendingMetadataConfirmed = false;
    bool updateExportDirectory = false;
    QString exportDirectory;
    QString sourceVideoPath;
  };
  struct VideoStageCommitResult {
    bool accepted = false;
    bool keepMetadata = false;
  };
  /// Only writer of workStage_, sourceVideoPath_, matchSourcePaths_,
  /// pendingMatchSourcePaths_, and pendingMetadataConfirmed_.
  VideoStageCommitResult commitVideoStage(VideoOpenStage::Action action,
                                          const VideoStageInput& input);
  void captureSettledVideoSnapshot();
  void restoreSettledVideoSnapshot();
  void closeVideoAfterExportCheck();
  void abandonFailedVideoOpen();
  void applyVideoCommandAvailability();
  void applyConfirmedGameSetup(const QString& filePath,
                               const QString& homeName,
                               const QString& awayName,
                               const QString& homeColor,
                               const QString& awayColor,
                               const QDate& gameDate,
                               const QString& homeAbbrev,
                               const QString& awayAbbrev);
  void resetSessionForOpenedVideo();
  void showPlayerForOpenedVideo(const QString& playbackPath);
  void showWorkChromeForOpenedVideo();
  void resetPresentationForOpenedVideo();
  void refreshSurfacesForOpenedVideo();
  void replaceOpenVideoWithFile(const QString& filePath);
  void replaceOpenVideoWithConcatenation(QStringList filePaths);

  QString suggestedXmlReportPath() const;
  bool startXmlReportJob(const QString& outputPath,
                         const QString& failureTitle,
                         const QString& emptyErrorFallback);
  bool writeSessionNotesBesideXml(const QString& xmlPath);
  QVector<PresentationQueue::Clip> copyPresentationQueueClips() const;
  void appendRetainedPlaybackDirectories(ExportJobRequest& request) const;
  ExportJobRequest buildPresentationExportRequest(
      const ExportSettingsDialog::Result& settings,
      const QVector<PresentationQueue::Clip>& queuedClips) const;

  bool xmlImportAvailable() const;
  bool xmlFileDropAllowed() const;
  void installXmlDragWatch();
  void watchWidgetForXmlDrag(QWidget* widget);
  bool handleXmlDragEvent(QEvent* event);
  void setXmlDropHighlightVisible(bool visible);
  void importXmlFromFile(const QString& filePath);

  std::optional<TagSession::ImportMode> promptXmlImportMode();
  std::optional<qint64> promptXmlSyncOffset(
      const XmlImporter::SyncAnchorResult& anchor,
      const QVector<XmlImporter::ParsedInstance>& instances);
  std::optional<XmlEventMappingDialog::ImportMappingResult> promptXmlEventMapping(
      const QVector<XmlImporter::ParsedInstance>& instances,
      qint64 offsetMs);
  void importMappedXmlTags(TagSession::ImportMode importMode,
                           const XmlEventMappingDialog::ImportMappingResult& importResult);

  // Mode and layout
  Mode mode_ = Mode::Tagging;
  VideoOpenStage::Stage workStage_ = VideoOpenStage::Stage::NoVideo;
  QStackedWidget* contentStack_ = nullptr;
  QWidget* mainContentContainer_ = nullptr;
  GameSetupWindow* gameSetupWidget_ = nullptr;
  QWidget* taggingSideColumn_ = nullptr;
  QWidget* tagsSection_ = nullptr;
  QWidget* tagsHeaderRow_ = nullptr;
  QSplitter* workOuterSplitter_ = nullptr;
  QSplitter* videoAndTagsSplitter_ = nullptr;
  QWidget* videoColumn_ = nullptr;
  QSplitter* workTagsNotesSplitter_ = nullptr;
  QStackedWidget* workSideStack_ = nullptr;
  QToolButton* modeTaggingButton_ = nullptr;
  QToolButton* modeAnalyzingButton_ = nullptr;
  QToolButton* modePresentingButton_ = nullptr;
  ModeToggleTrack* modeToggleTrack_ = nullptr;

  // Presentation mode
  QWidget* presentationBanner_ = nullptr;
  QLabel* presentationEventLabel_ = nullptr;
  QLabel* presentationContextLabel_ = nullptr;
  QLabel* presentationNoteLabel_ = nullptr;
  ClipTrimBar* presentationClipBar_ = nullptr;
  PresentationPanel* presentationPanel_ = nullptr;
  PresentationQueue* presentationQueue_ = nullptr;
  ExportJobManager* exportJobManager_ = nullptr;
  ExportJobsBar* exportJobsBar_ = nullptr;

  // close or swap video files:
  QToolButton* videoMuteButton_ = nullptr;
  VoiceCommandBar* voiceCommandBar_ = nullptr;
  VoiceCommandController* voiceCommandController_ = nullptr;
  SpeechCommandEngine* speechCommandEngine_ = nullptr;
  std::optional<qint64> pendingVoiceMarkMs_;
  // Gesture flags for Ctrl+Shift+V. Listening itself stays in VoiceCommandController.
  bool voiceShortcutGestureActive_ = false;
  bool voiceShortcutStartedListening_ = false;
  QElapsedTimer voiceShortcutPressTimer_;
  QToolButton* videoMenuButton_ = nullptr;
  QAction* replaceVideoAction_ = nullptr;
  QAction* closeVideoAction_ = nullptr;
  QAction* importXmlAction_ = nullptr;
  QAction* exportXmlAction_ = nullptr;
  QAction* clipDurationSettingsAction_ = nullptr;
  QAction* editGameControlsAction_ = nullptr;
  QAction* reduceMotionAction_ = nullptr;
  QAction* statsOverlayAction_ = nullptr;

  // UI:
  VideoPlayer* videoPlayer_ = nullptr;
  TagToastOverlay* tagToast_ = nullptr;
  GameControls* gameControls_ = nullptr;
  StatsWindow* statsWindow_ = nullptr;
  QWidget* notesColumn_ = nullptr;
  QDialog* statsOverlayDialog_ = nullptr;
  StatsWindow* statsOverlay_ = nullptr;
  QLabel* tagsHeaderLabel_ = nullptr;
  QToolButton* tagsFilterButton_ = nullptr;
  QToolButton* tagsRemoveFiltersButton_ = nullptr;
  QMenu* tagsFilterMenu_ = nullptr;
  QLabel* tagsFilterIndicator_ = nullptr;
  QToolButton* undoLastTagButton_ = nullptr;
  QTableView* tagsTable_ = nullptr;
  TagsTableModel* tagsModel_ = nullptr;

  QTimer* newTagFlashTimer_ = nullptr;

  TagSession* tagSession_ = nullptr;
  Telestration::Session* telestrationSession_ = nullptr;
  QVector<QMetaObject::Connection> tagSessionConnections_;
  QAction* filterSelectAllAction_ = nullptr;
  QAction* filterSelectNoneAction_ = nullptr;

  std::optional<CapturedMainEvent> capturedMainEvent_;

  QString sourceVideoPath_;
  /// Canonical source videos for the match that is open. Not the temporary
  /// playback file.
  QStringList matchSourcePaths_;
  /// Sources for a video that is still opening. Written only by commitVideoStage.
  QStringList pendingMatchSourcePaths_;
  /// True when the setup form confirmed team metadata for the pending sources.
  /// Written only by commitVideoStage.
  bool pendingMetadataConfirmed_ = false;
  /// Last settled video, restored when a failed open is abandoned so an export
  /// the user chose to keep is not left against a half-finished open.
  struct SettledVideoSnapshot {
    bool valid = false;
    QString sourceVideoPath;
    QStringList matchSourcePaths;
    QString exportDefaultDirectoryPath;
    int contentStackIndex = 0;
    bool metadataCaptured = false;
    QString homeTeamName;
    QString awayTeamName;
    QString homeTeamColor;
    QString awayTeamColor;
    QDate gameDate;
    QString homeAbbrev;
    QString awayAbbrev;
  };
  SettledVideoSnapshot settledVideoSnapshot_;
  /// True while the open match's session file is corrupt or a newer version.
  /// Saves leave that file on disk.
  bool sessionFileUnreadable_ = false;
  QLabel* sessionFileWarning_ = nullptr;
  QString exportDefaultDirectoryPath_;
  /// Concat, playback-prep, and export-retained temporary directories.
  std::unique_ptr<PlaybackTemporaryDirectoryController> playbackTemporaryDirectoryController_;
  /// Clip-note and match-note editors, debounce timers, and the unsaved clip draft.
  std::unique_ptr<NotesController> notesController_;
  /// Tags-table rebuild, event filter, and playhead highlight.
  std::unique_ptr<TagsTableController> tagsTableController_;
  /// Presentation playback state, queue signals, clip bar, Tab shortcuts, and stage text.
  std::unique_ptr<PresentationPlaybackController> presentationPlaybackController_;

  /// Bumps when a new open or concat replaces an in-flight one, so a queued
  /// completion from the previous job does not apply.
  int playbackPreparationGeneration_ = 0;
  int videoConcatenationGeneration_ = 0;
  std::unique_ptr<PlaybackVideoPreparer> activePlaybackPreparer_;
  std::unique_ptr<QTemporaryDir> activePlaybackPrepDirectory_;
  std::unique_ptr<VideoConcatenator> activeConcatenator_;
  std::unique_ptr<QTemporaryDir> activeConcatTemporaryDirectory_;

  QPointer<QWidget> xmlDropHighlight_;
  bool xmlDragClaimed_ = false;
  bool xmlImportActive_ = false;

  friend class ExplicitStateMachineTest;
};
