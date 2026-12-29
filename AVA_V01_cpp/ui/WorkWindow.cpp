#include "WorkWindow.h"
#include "NotesController.h"
#include "PlaybackTemporaryDirectoryController.h"
#include "PresentationPlaybackController.h"
#include "TagsTableController.h"
#include "TagsTableModel.h"
#include "ClipDurationSettingsDialog.h"
#include "GameControlsEditorDialog.h"
#include "QtPtr.h"
#include "PresentationPanel.h"
#include "../style/Motion.h"
#include "../style/StyleProps.h"
#include "../style/ThemeColors.h"
#include "../style/TextFit.h"
#include "../style/WorkDataView.h"
#include "../components/VideoPlayer.h"
#include "../components/TimelineBar.h"
#include "../components/GameControls.h"
#include "../components/TagToastOverlay.h"
#include "../components/MatchNotesEditor.h"
#include "../state/MatchSessionFile.h"
#include "../state/PresentationQueue.h"
#include "../state/EventLabelResolver.h"
#include "../state/TagSession.h"
#include "../state/Telestration.h"
#include "StatsWindow.h"
#include "GameSetupWindow.h"
#include "../i18n/AppLocale.h"
#include "../i18n/LocaleNotifier.h"
#include "../export/ClipTrimBar.h"
#include "../export/ExportSettingsDialog.h"
#include "../export/ExportClipBuilder.h"
#include "../export/ExportJobManager.h"
#include "../export/ExportJobsBar.h"
#include "../export/VideoConcatenator.h"
#include "../export/PlaybackVideoPreparer.h"
#include "../export/SessionNotesWriter.h"
#include "../export/XmlImporter.h"
#include "../export/XmlImportDrop.h"
#include "ReplaceVideoConfirmation.h"
#include "XmlDropHighlight.h"
#include "TextInputFocus.h"
#include "XmlSyncDialog.h"
#include "XmlEventMappingDialog.h"

#include "VideoControlsBar.h"
#include "../voice/SpeechCommandEngineFactory.h"
#include "../voice/VoiceCommandBar.h"
#include "../voice/VoiceCommandController.h"
#include "../voice/VoiceHostClock.h"

#include <QKeyEvent>

#include <QLabel>
#include <QLineEdit>
#include <QFileDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTemporaryDir>
#include <QToolButton>
#include <QMenu>
#include <QTimer>
#include <QIcon>
#include <QPointer>
#include <QAbstractItemView>
#include <QHeaderView>
#include <QTableView>
#include <QItemSelectionModel>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QAction>
#include <QKeySequence>

namespace {
constexpr int kVideoMuteFlashDurationMs = 150;

void setToolButtonFlashState(QToolButton* button, bool flashing) {
  if (!button) {
    return;
  }
  button->setProperty("flash", flashing);
  button->style()->unpolish(button);
  button->style()->polish(button);
  button->update();
}

}  // namespace
#include <QColor>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QFrame>
#include <QBoxLayout>
#include <QLayout>
#include <QDir>
#include <QFileInfo>
#include <QTimer>
#include <QDialog>
#include <QModelIndex>
#include <QSplitter>
#include <QSizePolicy>
#include <QHBoxLayout>
#include <QApplication>
#include <QDebug>
#include <QAbstractSpinBox>
#include <QChildEvent>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QResizeEvent>
#include <QTextEdit>

namespace {

Motion::ButtonColors tagButtonColors() {
    Motion::ButtonColors colors;
    colors.restBackground = Style::ThemeColors::transparent();
    colors.restBorder = Style::ThemeColors::transparent();
    colors.hoverBackground = Style::ThemeColors::hoverSurface();
    colors.hoverBorder = Style::ThemeColors::transparent();
    colors.pressedBackground = Style::ThemeColors::pressedSurface();
    colors.pressedBorder = Style::ThemeColors::transparent();
    return colors;
}

void configureModeToolButton(QToolButton* button, const QString& objectName, bool checked) {
    button->setObjectName(objectName);
    button->setCheckable(true);
    button->setChecked(checked);
    Style::setVariant(button, "ghost");
    Style::setSize(button, "sm");
    Style::usePointingHandCursor(button);
}

class XmlImportActivityGuard {
public:
    explicit XmlImportActivityGuard(bool& active) : active_(active) { active_ = true; }
    ~XmlImportActivityGuard() { active_ = false; }

    XmlImportActivityGuard(const XmlImportActivityGuard&) = delete;
    XmlImportActivityGuard& operator=(const XmlImportActivityGuard&) = delete;

private:
    bool& active_;
};

QString pathWithXmlSuffix(const QString& chosenPath) {
    const QFileInfo chosenInfo(chosenPath);
    if (chosenInfo.suffix().compare(QStringLiteral("xml"), Qt::CaseInsensitive) == 0) {
        return chosenPath;
    }
    return QDir(chosenInfo.absolutePath())
        .filePath(chosenInfo.completeBaseName() + QStringLiteral(".xml"));
}

} // namespace

class ModeToggleTrack final : public QWidget {
public:
    explicit ModeToggleTrack(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("WorkModeToggleGroup"));
        setAttribute(Qt::WA_StyledBackground, true);
    }
};

WorkWindow::WorkWindow(QWidget* parent)
    : QWidget(parent),
      playbackTemporaryDirectoryController_(std::make_unique<PlaybackTemporaryDirectoryController>()),
      notesController_(std::make_unique<NotesController>()),
      tagsTableController_(std::make_unique<TagsTableController>()),
      presentationPlaybackController_(std::make_unique<PresentationPlaybackController>()) {
    tagsTableController_->setNotesController(notesController_.get());
    presentationPlaybackController_->setHostWindow(this);
    presentationPlaybackController_->setPresentingQuery([this] { return mode_ == Mode::Presenting; });
    connect(presentationPlaybackController_.get(),
            &PresentationPlaybackController::leavePresentationRequested, this,
            &WorkWindow::leavePresentingForVideoChange, Qt::DirectConnection);
    setAttribute(Qt::WA_StyledBackground, true);
    buildUi();
    telestrationSession_ = new Telestration::Session(this);
    videoPlayer_->setTelestrationSession(telestrationSession_);
    videoPlayer_->setDrawingTagResolver([this](qint64 positionMs) {
        if (tagSession_ == nullptr) return std::optional<quint64>{};
        return Telestration::tagIdCoveringPosition(*tagSession_, positionMs);
    });
    presentationPlaybackController_->setTelestrationSession(telestrationSession_);
    wireSignals();
    applyModeChrome();
    applyUiStrings();
    syncSidePanelWidthLimits();
    installXmlDragWatch();
    applyVideoCommandAvailability();
}

WorkWindow::~WorkWindow() {
    // ~QWidget can emit focusChanged after this WorkWindow destructor has finished.
    if (QApplication* application = qobject_cast<QApplication*>(QApplication::instance())) {
        application->removeEventFilter(this);
        disconnect(application, &QApplication::focusChanged, this,
                   &WorkWindow::onApplicationFocusWidgetChanged);
    }
    notesController_->flushPendingClipNote();
    notesController_->saveMatchNoteDebounceFired();
    saveOpenMatchSession();
    presentationPlaybackController_->detachPresentationKeyboardShortcuts();
    disconnectTagSessionSignals();
    if (exportJobManager_) {
        exportJobManager_->cancelExportingJobs();
    }
    playbackTemporaryDirectoryController_->releaseForShutdown();
    if (voiceCommandController_) voiceCommandController_->setVideoOpen(false);
    if (speechCommandEngine_) speechCommandEngine_->stopListening();
    tagSession_ = nullptr;
    notesController_->setTagSession(nullptr);
    tagsTableController_->setTagSession(nullptr);
}

bool WorkWindow::shouldDeliverPlaybackKeyboardToVideoPlayer(const QWidget* focusWidget) const {
    if (!hasOpenVideo()) return false;
    if (!videoPlayer_ || !videoPlayer_->isMediaKeyboardControlActive()) return false;
    if (!focusWidget) return true;
    if (focusWidget->window() != window()) return false;
    if (!isAncestorOf(focusWidget)) return false;
    if (mode_ == Mode::Analyzing && notesController_->isClipNotesEditor(focusWidget)) return false;
    if (TextInputFocus::widgetIsTextInput(focusWidget)) return false;
    return true;
}

void WorkWindow::onApplicationFocusWidgetChanged(QWidget* /*oldFocus*/, QWidget* newFocus) {
    if (!videoPlayer_) {
        return;
    }
    const bool allowPlaybackShortcuts = shouldDeliverPlaybackKeyboardToVideoPlayer(newFocus);
    videoPlayer_->setPlaybackShortcutFocusGate(allowPlaybackShortcuts);
}

void WorkWindow::refreshPlaybackShortcutFocusGate() {
    onApplicationFocusWidgetChanged(nullptr, QApplication::focusWidget());
}

void WorkWindow::updateVideoMuteButton(bool muted) const {
    if (!videoMuteButton_) {
        return;
    }

    videoMuteButton_->setIcon(QIcon());
    videoMuteButton_->setText(muted ? AppLocale::trUi("vc.unmute") : AppLocale::trUi("vc.mute"));
    videoMuteButton_->setChecked(muted);
    videoMuteButton_->setToolTip(muted ? AppLocale::trUi("vc.tt.unmute") : AppLocale::trUi("vc.tt.mute"));
}

void WorkWindow::setVideoMuteButtonEnabled(bool enabled) {
    if (videoMuteButton_) {
        videoMuteButton_->setEnabled(enabled);
    }
}

void WorkWindow::flashVideoMuteButton() {
    if (!videoMuteButton_) {
        return;
    }

    auto* timer = videoMuteButton_->findChild<QTimer*>(QStringLiteral("flashClearTimer"),
                                                       Qt::FindDirectChildrenOnly);
    if (!timer) {
        timer = new QTimer(videoMuteButton_);
        timer->setObjectName(QStringLiteral("flashClearTimer"));
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, [buttonGuard = QPointer<QToolButton>(videoMuteButton_)]() {
            setToolButtonFlashState(buttonGuard, false);
        });
    }

    setToolButtonFlashState(videoMuteButton_, true);
    timer->start(kVideoMuteFlashDurationMs);
}

void WorkWindow::setConcatenatedVideoTemporaryDirectory(std::unique_ptr<QTemporaryDir> directory) {
    playbackTemporaryDirectoryController_->setConcatenatedVideoTemporaryDirectory(std::move(directory));
}

void WorkWindow::setExportDefaultDirectoryFromVideoPath(const QString& videoPath) {
    exportDefaultDirectoryPath_.clear();
    if (videoPath.trimmed().isEmpty()) return;

    const QFileInfo videoInfo(videoPath);
    exportDefaultDirectoryPath_ = videoInfo.absolutePath();
}

void WorkWindow::setPendingConcatenation(std::unique_ptr<VideoConcatenator> concatenator) {
    playbackTemporaryDirectoryController_->setPendingConcatenation(std::move(concatenator));
}

void WorkWindow::releaseTransientResources() {
    playbackTemporaryDirectoryController_->releaseTransientResources();
}

bool WorkWindow::confirmExportAllowsVideoRelease() {
    if (!exportJobManager_ || !exportJobManager_->hasExportingJob()) return true;

    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(AppLocale::trUi("export.busy_title"));
    box.setText(AppLocale::trUi("export.busy_message"));
    auto* waitButton = box.addButton(AppLocale::trUi("export.busy_wait"), QMessageBox::AcceptRole);
    auto* cancelExportButton =
        box.addButton(AppLocale::trUi("export.busy_cancel"), QMessageBox::DestructiveRole);
    box.setDefaultButton(waitButton);
    box.setEscapeButton(waitButton);
    const QString message = box.text();
    const auto labels = box.findChildren<QLabel*>();
    for (QLabel* label : labels) {
        if (label->text() != message) continue;
        label->setWordWrap(true);
        label->setMaximumWidth(460);
    }
    box.exec();
    if (box.clickedButton() != cancelExportButton) return false;
    exportJobManager_->cancelExportingJobs();
    return true;
}

void WorkWindow::showXmlImportAdjustmentNotice(int adjustedCount) {
    if (adjustedCount <= 0 || !tagsSection_) return;

    auto* label = tagsSection_->findChild<QLabel*>(QStringLiteral("ImportAdjustmentNotice"),
                                                   Qt::FindDirectChildrenOnly);
    if (!label) {
        label = new QLabel(tagsSection_);
        label->setObjectName(QStringLiteral("ImportAdjustmentNotice"));
        label->setWordWrap(true);
        label->setMinimumWidth(0);
        label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        Style::setRole(label, "muted");
        if (auto* layout = qobject_cast<QVBoxLayout*>(tagsSection_->layout())) {
            layout->insertWidget(1, label);
        }
    }

    const char* messageKey = adjustedCount == 1
        ? "xml_import.adjusted_before_start_one"
        : "xml_import.adjusted_before_start_many";
    label->setText(AppLocale::trUi(messageKey).arg(adjustedCount));
    label->show();

    auto* timer = label->findChild<QTimer*>(QStringLiteral("hideTimer"), Qt::FindDirectChildrenOnly);
    if (!timer) {
        timer = new QTimer(label);
        timer->setObjectName(QStringLiteral("hideTimer"));
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, label, [guard = QPointer<QLabel>(label)]() {
            if (guard) guard->hide();
        });
    }
    timer->start(8000);
}

void WorkWindow::abortVideoOpen(const QString& errorMessage) {
    if (!errorMessage.isEmpty()) {
        QMessageBox::warning(this, AppLocale::trUi("app.title"), errorMessage);
    }
    // Wait keeps the export. Closing anyway would leave the open half-applied:
    // pending paths, suspended notes, and a stage that no longer matches the player.
    if (!confirmExportAllowsVideoRelease()) {
        abandonFailedVideoOpen();
        return;
    }
    closeVideoAfterExportCheck();
}

void WorkWindow::applyUiStrings() const {
    if (modeTaggingButton_) {
        modeTaggingButton_->setText(AppLocale::trUi("mode.tagging"));
    }
    if (modeAnalyzingButton_) {
        modeAnalyzingButton_->setText(AppLocale::trUi("mode.analyzing"));
    }
    if (modePresentingButton_) {
        modePresentingButton_->setText(AppLocale::trUi("mode.presenting"));
    }
    if (replaceVideoAction_) replaceVideoAction_->setText(AppLocale::trUi("menu.replace_video"));
    if (closeVideoAction_) closeVideoAction_->setText(AppLocale::trUi("menu.close_video"));
    if (importXmlAction_) importXmlAction_->setText(AppLocale::trUi("menu.import_xml"));
    if (exportXmlAction_) exportXmlAction_->setText(AppLocale::trUi("menu.export_xml"));
    if (clipDurationSettingsAction_) {
        clipDurationSettingsAction_->setText(AppLocale::trUi("menu.clip_durations"));
    }
    if (editGameControlsAction_) {
        editGameControlsAction_->setText(AppLocale::trUi("menu.edit_controls"));
    }
    if (videoMenuButton_) videoMenuButton_->setText(AppLocale::trUi("menu.more"));
    if (reduceMotionAction_) {
        reduceMotionAction_->setText(AppLocale::trUi("menu.reduce_motion"));
        reduceMotionAction_->setToolTip(AppLocale::trUi("menu.reduce_motion_tooltip"));
    }
    if (tagsHeaderLabel_) tagsHeaderLabel_->setText(AppLocale::trUi("tags.header"));
    if (tagsFilterButton_) tagsFilterButton_->setText(AppLocale::trUi("tags.filter"));
    if (tagsRemoveFiltersButton_) tagsRemoveFiltersButton_->setText(AppLocale::trUi("tags.remove_filters"));
    if (undoLastTagButton_) {
        undoLastTagButton_->setText(AppLocale::trUi("tags.undo"));
        undoLastTagButton_->setToolTip(AppLocale::trUi("tags.undo_tooltip"));
    }
    notesController_->applyUiStrings();
    if (tagsModel_) {
        tagsModel_->setColumnHeaders({AppLocale::trUi("tags.col_time"), AppLocale::trUi("tags.col_team"),
                                      AppLocale::trUi("tags.col_event")});
    }
    if (videoMuteButton_) {
        updateVideoMuteButton(videoPlayer_ && videoPlayer_->controlsBar()
                                  ? videoPlayer_->controlsBar()->muted()
                                  : false);
    }
    if (voiceCommandBar_) voiceCommandBar_->applyUiStrings();
    if (voiceCommandController_) voiceCommandController_->applyUiLanguage();
    if (filterSelectAllAction_) filterSelectAllAction_->setText(AppLocale::trUi("filter.select_all"));
    if (filterSelectNoneAction_) filterSelectNoneAction_->setText(AppLocale::trUi("filter.select_none"));
    if (statsOverlayAction_) statsOverlayAction_->setToolTip(AppLocale::trUi("stats_overlay.tooltip"));
    if (statsOverlayDialog_) statsOverlayDialog_->setWindowTitle(AppLocale::trUi("stats.overlay_title"));
    if (sessionFileWarning_ && sessionFileUnreadable_) {
        sessionFileWarning_->setText(AppLocale::trUi("session.unreadable"));
    }
    if (gameSetupWidget_) gameSetupWidget_->applyUiStrings();
    if (statsWindow_) statsWindow_->applyUiStrings();
    if (exportJobsBar_) exportJobsBar_->applyUiStrings();
}

void WorkWindow::onApplicationLanguageChanged() {
    applyUiStrings();
    if (gameControls_) gameControls_->applyUiLanguage();
    if (statsOverlay_) statsOverlay_->applyUiStrings();
    if (videoPlayer_ && videoPlayer_->controlsBar()) videoPlayer_->controlsBar()->applyUiStrings();
    if (presentationPanel_) presentationPanel_->applyUiStrings();
    if (voiceCommandBar_) voiceCommandBar_->applyUiStrings();
    if (voiceCommandController_) voiceCommandController_->applyUiLanguage();
    syncSidePanelWidthLimits();
    presentationPlaybackController_->updatePresentationStage();
    tagsTableController_->syncFilterMenu();
    tagsTableController_->refreshTagsTableRows();
}

void WorkWindow::disconnectTagSessionSignals() {
    for (const QMetaObject::Connection& connection : tagSessionConnections_) {
        QObject::disconnect(connection);
    }
    tagSessionConnections_.clear();
    notesController_->disconnectTagSessionSignals();
}

void WorkWindow::applySessionTeamIdentity() {
    if (gameControls_) {
        if (tagSession_) {
            gameControls_->setSessionTeamNames(tagSession_->homeTeamName(), tagSession_->awayTeamName(),
                                               tagSession_->homeTeamColor(), tagSession_->awayTeamColor());
        } else {
            gameControls_->setSessionTeamNames(QString(), QString(), QString(), QString());
        }
    }
    tagsTableController_->refreshTagsTableRows();
    presentationPlaybackController_->updatePresentationStage();
    if (presentationPanel_) presentationPanel_->refreshFromSession();
}

void WorkWindow::setTagSession(TagSession* session) {
    if (tagSession_ == session) return;

    notesController_->flushPendingClipNote();
    disconnectTagSessionSignals();

    if (telestrationSession_) telestrationSession_->clear();
    tagSession_ = session;
    notesController_->setTagSession(session);
    tagsTableController_->setTagSession(session);
    bindTagSessionToSurfaces();
    if (gameControls_) {
        gameControls_->setTagSession(tagSession_);
        gameControls_->setTeamSide(tagSession_ ? TagSession::TeamSide::Home
                                               : TagSession::TeamSide::Unspecified);
    }
    tagsTableController_->syncFilterMenu();
    applySessionTeamIdentity();
    notesController_->loadMatchNote();

    if (tagSession_) connectTagSessionSignals();
    pushEventLabelOverridesToGameControls();
}

void WorkWindow::saveOpenMatchSession() {
    const bool committedVideo = workStage_ == VideoOpenStage::Stage::VideoOpen ||
                                workStage_ == VideoOpenStage::Stage::Replacing;
    if (!committedVideo || matchSourcePaths_.isEmpty() || tagSession_ == nullptr) return;
    notesController_->flushPendingClipNote();
    notesController_->saveMatchNoteDebounceFired();
    const MatchSessionFile::Document document = MatchSessionFile::capture(
        *tagSession_, presentationQueue_, telestrationSession_, matchSourcePaths_);
    const MatchSessionFile::SaveResult result = MatchSessionFile::saveForSources(matchSourcePaths_, document);
    if (result.status != MatchSessionFile::SaveStatus::Saved && !result.errorMessage.isEmpty()) {
        qWarning("%s", qPrintable(result.errorMessage));
    }
}

void WorkWindow::showSessionFileWarning(bool show) {
    sessionFileUnreadable_ = show;
    if (!sessionFileWarning_) return;
    if (!show) {
        sessionFileWarning_->hide();
        return;
    }
    sessionFileWarning_->setText(AppLocale::trUi("session.unreadable"));
    sessionFileWarning_->show();
}

void WorkWindow::restoreOpenedMatchSession(bool keepMetadata) {
    if (tagSession_ == nullptr || matchSourcePaths_.isEmpty()) return;
    const MatchSessionFile::LoadResult loaded = MatchSessionFile::loadForSources(matchSourcePaths_);
    const bool unreadable = loaded.status == MatchSessionFile::LoadStatus::Corrupt ||
                            loaded.status == MatchSessionFile::LoadStatus::NewerVersion;
    if (unreadable) {
        const QString detail = loaded.errorMessage.isEmpty()
                                   ? QStringLiteral("Match session: the file could not be read.")
                                   : loaded.errorMessage;
        qWarning("%s Changes to this match will not be saved.", qPrintable(detail));
    } else if (loaded.status != MatchSessionFile::LoadStatus::Loaded &&
               loaded.status != MatchSessionFile::LoadStatus::Missing &&
               !loaded.errorMessage.isEmpty()) {
        qWarning("%s", qPrintable(loaded.errorMessage));
    }
    showSessionFileWarning(unreadable);
    if (loaded.status == MatchSessionFile::LoadStatus::Loaded) {
        MatchSessionFile::apply(loaded.document, *tagSession_, presentationQueue_, telestrationSession_,
                                keepMetadata);
        return;
    }
    tagSession_->clearEventLabelOverrides();
}

void WorkWindow::pushEventLabelOverridesToGameControls() {
    if (!gameControls_) return;
    if (tagSession_) {
        gameControls_->setEventLabelOverrides(tagSession_->eventLabelOverrides());
    } else {
        gameControls_->setEventLabelOverrides(EventLabelOverrides::Table{});
    }
}

void WorkWindow::onEventLabelOverridesChanged() {
    pushEventLabelOverridesToGameControls();
    tagsTableController_->syncFilterMenu();
    tagsTableController_->refreshTagsTableRows();
}

void WorkWindow::bindTagSessionToSurfaces() {
    if (statsWindow_) statsWindow_->setTagSession(tagSession_);
    if (statsOverlay_) statsOverlay_->setTagSession(tagSession_);
    // Stage text reads the session while the queue emits during setTagSession.
    presentationPlaybackController_->setTagSession(tagSession_);
    if (presentationQueue_) presentationQueue_->setTagSession(tagSession_);
    if (presentationPanel_) presentationPanel_->setTagSession(tagSession_);
}

void WorkWindow::connectTagSessionSignals() {
    notesController_->connectTagSessionSignals();
    tagSessionConnections_.append(connect(
        tagSession_, &TagSession::tagsChanged, this, &WorkWindow::onTagSessionTagsChanged));
    tagSessionConnections_.append(connect(
        tagSession_, &TagSession::gameMetadataChanged, this, &WorkWindow::onTagSessionGameMetadataChanged));
    tagSessionConnections_.append(connect(
        tagSession_, &TagSession::eventLabelOverridesChanged, this,
        &WorkWindow::onEventLabelOverridesChanged));
    tagSessionConnections_.append(connect(
        tagSession_, &TagSession::tagIntervalChanged, tagsTableController_.get(),
        &TagsTableController::refreshRowWhenStoredMarkMoves));
}

void WorkWindow::onTagSessionTagsChanged(quint64 addedTagId) {
    if (!tagSession_) return;
    tagsTableController_->syncFilterMenu();
    tagsTableController_->refreshTagsTableRows(addedTagId);
    if (addedTagId != 0) flashNewTagRow(addedTagId);
}

void WorkWindow::onTagSessionGameMetadataChanged() {
    if (!tagSession_) return;
    applySessionTeamIdentity();
}

void WorkWindow::syncModeToggleChecks() {
    setModeToggleButtonsChecked();
}

void WorkWindow::setModeToggleButtonsChecked() {
    if (modeTaggingButton_) modeTaggingButton_->setChecked(mode_ == Mode::Tagging);
    if (modeAnalyzingButton_) modeAnalyzingButton_->setChecked(mode_ == Mode::Analyzing);
    if (modePresentingButton_) modePresentingButton_->setChecked(mode_ == Mode::Presenting);
}

bool WorkWindow::isAllowedModeTransition(Mode from, Mode to) {
    auto known = [](Mode mode) {
        switch (mode) {
        case Mode::Tagging:
        case Mode::Analyzing:
        case Mode::Presenting:
            return true;
        }
        return false;
    };
    return known(from) && known(to);
}

bool WorkWindow::transitionMode(Mode mode) {
    if (!isAllowedModeTransition(mode_, mode)) {
        qWarning("WorkWindow: refused illegal mode transition from %d to %d",
                 static_cast<int>(mode_), static_cast<int>(mode));
        Q_ASSERT_X(false, "WorkWindow::transitionMode", "illegal work mode transition");
        return false;
    }
    if (mode_ == mode) return true;
    mode_ = mode;
    emit workModeChanged();
    return true;
}

void WorkWindow::setMode(Mode mode) {
    if (mode_ == mode) {
        syncModeToggleChecks();
        return;
    }
    notesController_->flushPendingClipNote();
    if (mode_ == Mode::Presenting && mode != Mode::Presenting) {
        presentationPlaybackController_->leavePresentationPlayback();
    }
    if (!transitionMode(mode)) return;
    applyModeChrome();
    if (mode == Mode::Presenting) {
        if (presentationPanel_) presentationPanel_->refreshFromSession();
        presentationPlaybackController_->enterPresentationPlayback();
    }
    setModeToggleButtonsChecked();
    refreshPlaybackShortcutFocusGate();
}

void WorkWindow::leavePresentingForVideoChange() {
    // Closing or loading a video leaves Presenting. The next video would otherwise
    // open there with the Tab filter already removed, and setMode would not install it again.
    // Order stays: Tagging, detach the Tab filter, then chrome.
    if (mode_ != Mode::Tagging) {
        if (!transitionMode(Mode::Tagging)) return;
    }
    presentationPlaybackController_->detachPresentationKeyboardShortcuts();
    applyModeChrome();
    syncModeToggleChecks();
}

void WorkWindow::applyModeChrome() {
    const bool isTagging = mode_ == Mode::Tagging;
    const bool isAnalyzing = mode_ == Mode::Analyzing;
    const bool isPresenting = mode_ == Mode::Presenting;

    updatePresentationChromeVisibility(isPresenting);
    placeNotesColumnForMode(isTagging, isAnalyzing);
    if (tagsHeaderRow_) tagsHeaderRow_->setVisible(isAnalyzing);
    showModeSidePage(isTagging, isAnalyzing, isPresenting);
    applyModeSizePolicies(isTagging, isAnalyzing, isPresenting);
    placeSidePanelOnTheLeft();
    applySidePanelCompressedWidth();
    updateTagToastForMode(isTagging);
    if (videoPlayer_) videoPlayer_->setPresentationDrawingsActive(isPresenting);
    refreshVoiceCommandAvailability();
}

void WorkWindow::updatePresentationChromeVisibility(bool isPresenting) {
    if (presentationBanner_) presentationBanner_->setVisible(isPresenting);
    if (presentationClipBar_) presentationClipBar_->setVisible(isPresenting);
    if (workTagsNotesSplitter_) workTagsNotesSplitter_->setVisible(!isPresenting);
}

void WorkWindow::placeNotesColumnForMode(bool isTagging, bool isAnalyzing) {
    if (!notesColumn_) return;
    const bool showNotes = isTagging || isAnalyzing;
    notesColumn_->setVisible(showNotes);

    if (isTagging && taggingSideColumn_) {
        if (workTagsNotesSplitter_ && workTagsNotesSplitter_->indexOf(notesColumn_) >= 0) {
            notesColumn_->setParent(nullptr);
        }
        if (auto* sideLayout = qobject_cast<QVBoxLayout*>(taggingSideColumn_->layout())) {
            if (sideLayout->indexOf(notesColumn_) < 0) {
                notesColumn_->setParent(taggingSideColumn_);
                sideLayout->addWidget(notesColumn_, 1);
            }
        }
    } else if (isAnalyzing && workTagsNotesSplitter_) {
        if (taggingSideColumn_) {
            if (auto* sideLayout = qobject_cast<QVBoxLayout*>(taggingSideColumn_->layout())) {
                if (sideLayout->indexOf(notesColumn_) >= 0) {
                    sideLayout->removeWidget(notesColumn_);
                }
            }
        }
        if (workTagsNotesSplitter_->indexOf(notesColumn_) < 0) {
            workTagsNotesSplitter_->addWidget(notesColumn_);
            workTagsNotesSplitter_->setStretchFactor(0, 1);
            workTagsNotesSplitter_->setStretchFactor(1, 1);
        }
    }
}

void WorkWindow::showModeSidePage(bool isTagging, bool isAnalyzing, bool isPresenting) {
    if (!workSideStack_) return;
    // Every mode owns one page. Leaving this unset keeps the previous
    // page, so returning to tagging still shows the analyzing panel.
    QWidget* page = nullptr;
    if (isTagging) page = taggingSideColumn_;
    else if (isAnalyzing) page = statsWindow_;
    else if (isPresenting) page = presentationPanel_;
    if (page) workSideStack_->setCurrentWidget(page);
}

void WorkWindow::applyModeSizePolicies(bool isTagging, bool isAnalyzing, bool isPresenting) {
    // Preferred can shrink to the longest button word. Minimum treated each
    // button's full line as a hard floor, which locked this column near 472px.
    // Hidden stack pages are Ignored so stats and presentation cannot hold
    // the tagging column open.
    if (gameControls_) {
        gameControls_->setMinimumWidth(GameControls::kMinimumPanelWidthPx);
        gameControls_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    }
    if (notesColumn_) {
        notesColumn_->setMinimumWidth(0);
        notesColumn_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    }
    if (taggingSideColumn_) {
        taggingSideColumn_->setSizePolicy(isTagging ? QSizePolicy::Preferred : QSizePolicy::Ignored,
                                        QSizePolicy::Preferred);
    }
    if (statsWindow_) {
        statsWindow_->setSizePolicy(isAnalyzing ? QSizePolicy::Preferred : QSizePolicy::Ignored,
                                    QSizePolicy::Preferred);
    }
    if (presentationPanel_) {
        presentationPanel_->setSizePolicy(isPresenting ? QSizePolicy::Preferred : QSizePolicy::Ignored,
                                          QSizePolicy::Preferred);
    }
    if (presentationPanel_) {
        const int presentingFloor = isPresenting ? presentationPanel_->contentMinimumWidth() : 0;
        presentationPanel_->setMinimumWidth(presentingFloor);
    }
    if (workSideStack_) {
        workSideStack_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        workSideStack_->setMinimumWidth(isPresenting ? sidePanelFloorForCurrentMode()
                                                     : GameControls::kMinimumPanelWidthPx);
        workSideStack_->setMaximumWidth(kMaximumSidePanelWidthPx);
    }
    applyVideoColumnFloor();
}

void WorkWindow::placeSidePanelOnTheLeft() {
    // Every mode keeps the side column on the left, next to the hand on the keys.
    if (!workOuterSplitter_ || !workSideStack_ || workOuterSplitter_->indexOf(workSideStack_) < 0) return;
    if (workOuterSplitter_->indexOf(workSideStack_) != 0) {
        workOuterSplitter_->insertWidget(0, workSideStack_);
    }
    workOuterSplitter_->setStretchFactor(0, 0);
    workOuterSplitter_->setStretchFactor(1, 4);
}

void WorkWindow::applyVideoColumnFloor() {
    if (videoPlayer_) videoPlayer_->setMinimumWidth(kMinimumVideoColumnWidthPx);
    if (videoColumn_) videoColumn_->setMinimumWidth(kMinimumVideoColumnWidthPx);
    if (videoAndTagsSplitter_) videoAndTagsSplitter_->setMinimumWidth(kMinimumVideoColumnWidthPx);
}

int WorkWindow::sidePanelFloorForCurrentMode() const {
    int floor = GameControls::kMinimumPanelWidthPx;
    if (mode_ == Mode::Presenting && presentationPanel_) {
        floor = qMax(floor, presentationPanel_->contentMinimumWidth());
    }
    return floor;
}

void WorkWindow::syncSidePanelWidthLimits() {
    applyModeSizePolicies(mode_ == Mode::Tagging, mode_ == Mode::Analyzing, mode_ == Mode::Presenting);
    enforceSidePanelWidthLimits();
}

void WorkWindow::updateTagToastForMode(bool isTagging) {
    if (!tagToast_) return;
    if (isTagging) tagToast_->resumeOpenChain();
    else tagToast_->suspend();
}

void WorkWindow::applySidePanelCompressedWidth() {
    if (!workOuterSplitter_ || !workOuterSplitter_->isVisible() || !workSideStack_) return;

    const int sideMinimumWidth = qMax(workSideStack_->minimumWidth(), sidePanelFloorForCurrentMode());
    const int totalWidth = workOuterSplitter_->width();
    if (totalWidth <= sideMinimumWidth) return;

    const int videoWidth = qMax(0, totalWidth - sideMinimumWidth);
    workOuterSplitter_->setSizes({sideMinimumWidth, videoWidth});
    enforceSidePanelWidthLimits();
}

void WorkWindow::enforceSidePanelWidthLimits() {
    if (!workOuterSplitter_ || !workSideStack_) return;

    const int sideIndex = workOuterSplitter_->indexOf(workSideStack_);
    if (sideIndex < 0) return;

    QList<int> sizes = workOuterSplitter_->sizes();
    if (sizes.size() < 2 || sideIndex >= sizes.size()) return;

    const int videoIndex = sideIndex == 0 ? 1 : 0;
    const int total = sizes.at(sideIndex) + sizes.at(videoIndex);
    if (total <= 0) return;

    const int sideFloor = qMax(workSideStack_->minimumWidth(), sidePanelFloorForCurrentMode());
    if (total <= sideFloor) return;

    int sideCeiling = kMaximumSidePanelWidthPx;
    if (total > sideFloor + kMinimumVideoColumnWidthPx) {
        sideCeiling = qMin(sideCeiling, total - kMinimumVideoColumnWidthPx);
    }
    if (sideCeiling < sideFloor) sideCeiling = sideFloor;

    const int sideWidth = qBound(sideFloor, sizes.at(sideIndex), sideCeiling);
    if (sideWidth == sizes.at(sideIndex)) return;

    sizes[sideIndex] = sideWidth;
    sizes[videoIndex] = total - sideWidth;
    const QSignalBlocker blocker(workOuterSplitter_);
    workOuterSplitter_->setSizes(sizes);
}

WorkWindow::PendingTagPeriodAndTeam WorkWindow::pendingTagPeriodAndTeam() const {
    PendingTagPeriodAndTeam context;
    if (tagSession_) context.period = tagSession_->currentPeriodLabel();
    if (gameControls_) context.team = gameControls_->selectedTeamSide();
    return context;
}

void WorkWindow::buildUi() {
    setObjectName("AppRoot");

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    contentStack_ = new QStackedWidget(this);
    mainContentContainer_ = new QWidget(this);
    auto* mainContentLayout = new QVBoxLayout(mainContentContainer_);
    mainContentLayout->setContentsMargins(kContentMarginPx, kContentMarginPx, kContentMarginPx,
                                          kContentMarginPx);
    mainContentLayout->setSpacing(4);
    mainContentLayout->addWidget(buildTopToolbar(mainContentContainer_));

    sessionFileWarning_ = new QLabel(mainContentContainer_);
    sessionFileWarning_->setObjectName(QStringLiteral("SessionFileWarning"));
    sessionFileWarning_->setTextFormat(Qt::PlainText);
    sessionFileWarning_->setWordWrap(true);
    sessionFileWarning_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    Style::setRole(sessionFileWarning_, "exportError");
    sessionFileWarning_->hide();
    mainContentLayout->addWidget(sessionFileWarning_);

    auto* contentArea = new QWidget(mainContentContainer_);
    auto* contentAreaLayout = new QVBoxLayout(contentArea);
    contentAreaLayout->setContentsMargins(0, 0, 0, 0);
    contentAreaLayout->setSpacing(0);
    mainContentLayout->addWidget(contentArea, 1);

    gameSetupWidget_ = new GameSetupWindow(this);
    contentStack_->addWidget(gameSetupWidget_);
    contentStack_->addWidget(mainContentContainer_);
    contentStack_->setCurrentIndex(0);

    rootLayout->addWidget(contentStack_);
    buildExportJobsBar(rootLayout);
    buildTaggingSideColumn();
    buildTagsSection();
    buildGameControlsAndStatsWindow();
    buildNotesColumn();
    buildVideoStageColumn();
    assembleWorkSplitters(contentAreaLayout);
    buildPresentationUi();
    hideChromeUntilVideoOpens();
}

QWidget* WorkWindow::buildTopToolbar(QWidget* parent) {
    auto* topRow = new QWidget(parent);
    auto* topLayout = new QHBoxLayout(topRow);
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->setSpacing(12);
    buildModeToggle(topRow, topLayout);
    buildVideoToolbar(topLayout);
    return topRow;
}

void WorkWindow::buildModeToggle(QWidget* topRow, QHBoxLayout* topLayout) {
    modeToggleTrack_ = new ModeToggleTrack(topRow);

    modeTaggingButton_ = new QToolButton(modeToggleTrack_);
    configureModeToolButton(modeTaggingButton_, QStringLiteral("WorkModeTaggingButton"), true);

    modeAnalyzingButton_ = new QToolButton(modeToggleTrack_);
    configureModeToolButton(modeAnalyzingButton_, QStringLiteral("WorkModeAnalyzingButton"), false);

    modePresentingButton_ = new QToolButton(modeToggleTrack_);
    configureModeToolButton(modePresentingButton_, QStringLiteral("WorkModePresentingButton"), false);

    auto* modeToggleLayout = new QHBoxLayout(modeToggleTrack_);
    modeToggleLayout->setContentsMargins(2, 2, 2, 2);
    modeToggleLayout->setSpacing(2);
    modeToggleLayout->addWidget(modeTaggingButton_);
    modeToggleLayout->addWidget(modeAnalyzingButton_);
    modeToggleLayout->addWidget(modePresentingButton_);
    topLayout->addWidget(modeToggleTrack_);
    topLayout->addSpacing(16);
}

void WorkWindow::buildVideoToolbar(QHBoxLayout* topLayout) {
    auto* videoControlsRow = new QWidget(this);
    auto* videoControlsLayout = new QHBoxLayout(videoControlsRow);
    videoControlsLayout->setContentsMargins(0, 0, 0, 0);
    videoControlsLayout->setSpacing(8);
    videoControlsLayout->addStretch(1);
    buildVoiceCommandBar(videoControlsLayout);
    buildVideoMuteButton(videoControlsLayout);
    buildVideoSettingsMenu(videoControlsLayout);
    topLayout->addWidget(videoControlsRow, 1);
}

void WorkWindow::buildVideoMuteButton(QHBoxLayout* videoControlsLayout) {
    videoMuteButton_ = new QToolButton(this);
    videoMuteButton_->setObjectName(QStringLiteral("VideoMuteButton"));
    videoMuteButton_->setCheckable(true);
    videoMuteButton_->setMinimumWidth(0);
    Style::setVariant(videoMuteButton_, "ghost");
    Style::setSize(videoMuteButton_, "sm");
    Style::usePointingHandCursor(videoMuteButton_);
    videoMuteButton_->setFocusPolicy(Qt::NoFocus);
    videoMuteButton_->setEnabled(false);
    updateVideoMuteButton(false);
    videoControlsLayout->addWidget(videoMuteButton_, 0, Qt::AlignRight | Qt::AlignVCenter);
}

void WorkWindow::buildVoiceCommandBar(QHBoxLayout* videoControlsLayout) {
    speechCommandEngine_ = createSpeechCommandEngine().release();
    speechCommandEngine_->setParent(this);
    voiceCommandController_ = new VoiceCommandController(speechCommandEngine_, this, this);
    voiceCommandBar_ = new VoiceCommandBar(voiceCommandController_, this);
    videoControlsLayout->addWidget(voiceCommandBar_, 0, Qt::AlignRight | Qt::AlignVCenter);

    if (QApplication* application = qobject_cast<QApplication*>(QApplication::instance())) {
        application->installEventFilter(this);
    }
    refreshVoiceCommandAvailability();
}

void WorkWindow::buildVideoSettingsMenu(QHBoxLayout* videoControlsLayout) {
    videoMenuButton_ = new QToolButton(this);
    videoMenuButton_->setObjectName(QStringLiteral("VideoMenuButton"));
    videoMenuButton_->setText(AppLocale::trUi("menu.more"));
    videoMenuButton_->setMinimumWidth(0);
    Style::setVariant(videoMenuButton_, "ghost");
    Style::setSize(videoMenuButton_, "sm");
    videoMenuButton_->setPopupMode(QToolButton::InstantPopup);
    Style::usePointingHandCursor(videoMenuButton_);
    videoMenuButton_->setFocusPolicy(Qt::NoFocus);
    auto* videoMenu = new QMenu(videoMenuButton_);
    replaceVideoAction_ = videoMenu->addAction(QString());
    closeVideoAction_ = videoMenu->addAction(QString());
    videoMenu->addSeparator();
    importXmlAction_ = videoMenu->addAction(QString());
    importXmlAction_->setObjectName(QStringLiteral("ImportXmlAction"));
    exportXmlAction_ = videoMenu->addAction(QString());
    exportXmlAction_->setObjectName(QStringLiteral("ExportXmlAction"));
    clipDurationSettingsAction_ = videoMenu->addAction(QString());
    editGameControlsAction_ = videoMenu->addAction(QString());
    videoMenu->addSeparator();
    reduceMotionAction_ = videoMenu->addAction(QString());
    reduceMotionAction_->setCheckable(true);
    reduceMotionAction_->setChecked(Motion::reducedMotionPreferred());
    videoMenuButton_->setMenu(videoMenu);
    videoControlsLayout->addWidget(videoMenuButton_, 0, Qt::AlignRight | Qt::AlignVCenter);
}

void WorkWindow::buildExportJobsBar(QVBoxLayout* rootLayout) {
    exportJobManager_ = new ExportJobManager(this);
    playbackTemporaryDirectoryController_->setExportJobManager(exportJobManager_);
    exportJobsBar_ = new ExportJobsBar(exportJobManager_, this);
    rootLayout->addWidget(exportJobsBar_, 0);
}

void WorkWindow::buildTaggingSideColumn() {
    taggingSideColumn_ = new QWidget(this);
    // Object name stays TaggingRightCol so the compact-button QSS keeps matching
    // after the column moves to the left of the video.
    taggingSideColumn_->setObjectName(QStringLiteral("TaggingRightCol"));
    auto* taggingSideColumnLayout = new QVBoxLayout(taggingSideColumn_);
    taggingSideColumnLayout->setContentsMargins(0, 0, 0, 0);
}

void WorkWindow::buildTagsSection() {
    tagsSection_ = new QWidget(this);
    auto* tagsSectionLayout = new QVBoxLayout(tagsSection_);
    tagsSectionLayout->setContentsMargins(0, 0, 0, 0);
    tagsSectionLayout->setSpacing(4);
    buildTagsHeaderRow(tagsSectionLayout);
    buildTagsTable(tagsSectionLayout);
}

void WorkWindow::buildTagsHeaderRow(QVBoxLayout* tagsSectionLayout) {
    tagsHeaderRow_ = new QWidget(tagsSection_);
    auto* tagsHeaderLayout = new QHBoxLayout(tagsHeaderRow_);
    tagsHeaderLayout->setContentsMargins(0, 0, 0, 0);
    tagsHeaderLayout->setSpacing(8);

    tagsHeaderLabel_ = new QLabel(tagsHeaderRow_);
    Style::setRole(tagsHeaderLabel_, "muted");

    tagsFilterButton_ = new QToolButton(tagsHeaderRow_);
    Style::setVariant(tagsFilterButton_, "ghost");
    Style::setSize(tagsFilterButton_, "sm");
    tagsFilterButton_->setPopupMode(QToolButton::InstantPopup);
    Style::usePointingHandCursor(tagsFilterButton_);
    tagsRemoveFiltersButton_ = new QToolButton(tagsHeaderRow_);
    Style::setVariant(tagsRemoveFiltersButton_, "ghost");
    Style::setSize(tagsRemoveFiltersButton_, "sm");
    Style::usePointingHandCursor(tagsRemoveFiltersButton_);
    tagsRemoveFiltersButton_->hide();
    buildTagsFilterMenu();

    auto* filterIndicator = new Style::ElidingLabel(tagsHeaderRow_);
    filterIndicator->setMinimumWidth(0);
    filterIndicator->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    tagsFilterIndicator_ = filterIndicator;
    Style::setRole(tagsFilterIndicator_, "muted");
    tagsFilterIndicator_->hide();

    undoLastTagButton_ = new QToolButton(tagsHeaderRow_);
    Style::setVariant(undoLastTagButton_, "ghost");
    Style::setSize(undoLastTagButton_, "sm");
    Style::usePointingHandCursor(undoLastTagButton_);
    Motion::installButtonHover(tagsFilterButton_, tagButtonColors());
    Motion::installButtonHover(tagsRemoveFiltersButton_, tagButtonColors());
    Motion::installButtonHover(undoLastTagButton_, tagButtonColors());

    tagsHeaderLayout->addWidget(tagsHeaderLabel_, 0);
    tagsHeaderLayout->addStretch(1);
    tagsHeaderLayout->addWidget(tagsFilterIndicator_, 0);
    tagsHeaderLayout->addWidget(undoLastTagButton_, 0);
    tagsHeaderLayout->addWidget(tagsRemoveFiltersButton_, 0);
    tagsHeaderLayout->addWidget(tagsFilterButton_, 0);
    tagsSectionLayout->addWidget(tagsHeaderRow_);
    tagsTableController_->setFilterWidgets(tagsFilterMenu_,
                                           filterSelectAllAction_,
                                           filterSelectNoneAction_,
                                           tagsFilterIndicator_,
                                           tagsRemoveFiltersButton_);
}

void WorkWindow::buildTagsFilterMenu() {
    tagsFilterMenu_ = new QMenu(tagsFilterButton_);
    tagsFilterMenu_->setObjectName(QStringLiteral("TagsFilterMenu"));
    tagsFilterButton_->setMenu(tagsFilterMenu_);
    filterSelectAllAction_ = tagsFilterMenu_->addAction(QString());
    filterSelectNoneAction_ = tagsFilterMenu_->addAction(QString());
    tagsFilterMenu_->addSeparator();
}

void WorkWindow::buildTagsTable(QVBoxLayout* tagsSectionLayout) {
    tagsModel_ = new TagsTableModel(this);
    tagsModel_->setColumnHeaders({AppLocale::trUi("tags.col_time"), AppLocale::trUi("tags.col_team"),
                                  AppLocale::trUi("tags.col_event")});
    tagsTable_ = new QTableView(tagsSection_);
    tagsTable_->setObjectName("TagsTable");
    tagsTable_->setModel(tagsModel_);
    Style::configureWorkDataView(tagsTable_);
    tagsTable_->horizontalHeader()->setStretchLastSection(true);
    tagsTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tagsTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tagsTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    const int rowHeight = Style::workDataViewRowHeight(tagsTable_);
    const int headerHeight = tagsTable_->horizontalHeader()->sizeHint().height();
    tagsTable_->setMinimumHeight(rowHeight * 2 + headerHeight);
    tagsTable_->setMaximumHeight(QWIDGETSIZE_MAX);
    tagsSectionLayout->addWidget(tagsTable_, 1);
    tagsTableController_->setTagsTable(tagsTable_, tagsModel_);
    notesController_->setTagsTable(tagsTable_, tagsModel_);
}

void WorkWindow::buildGameControlsAndStatsWindow() {
    gameControls_ = new GameControls(this);
    gameControls_->setMinimumWidth(GameControls::kMinimumPanelWidthPx);
    static_cast<QVBoxLayout*>(taggingSideColumn_->layout())->addWidget(gameControls_, 0);
    statsWindow_ = new StatsWindow(this);
    statsWindow_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    statsWindow_->setMinimumHeight(180);
}

void WorkWindow::buildNotesColumn() {
    notesColumn_ = new QWidget(this);
    notesColumn_->setObjectName(QStringLiteral("MatchNotesColumn"));
    auto* notesColumnLayout = new QVBoxLayout(notesColumn_);
    notesColumnLayout->setContentsMargins(0, 0, 0, 0);
    notesColumnLayout->setSpacing(6);

    auto* matchNotesLabel = new QLabel(notesColumn_);
    Style::setRole(matchNotesLabel, "muted");
    auto* matchNotesEditor = new MatchNotesEditor(notesColumn_);
    matchNotesEditor->setMinimumWidth(0);
    matchNotesEditor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto* clipNotesLabel = new QLabel(notesColumn_);
    Style::setRole(clipNotesLabel, "muted");
    auto* clipNotesEditor = new QPlainTextEdit(notesColumn_);
    clipNotesEditor->setMaximumHeight(88);
    clipNotesEditor->setMinimumHeight(64);
    clipNotesEditor->setMinimumWidth(0);
    clipNotesEditor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    Style::setRole(clipNotesEditor, "muted");

    notesColumnLayout->addWidget(matchNotesLabel);
    notesColumnLayout->addWidget(matchNotesEditor, 1);
    notesColumnLayout->addWidget(clipNotesLabel);
    notesColumnLayout->addWidget(clipNotesEditor, 0);
    notesController_->setNotesColumnWidgets(matchNotesLabel, matchNotesEditor, clipNotesLabel, clipNotesEditor);
    static_cast<QVBoxLayout*>(taggingSideColumn_->layout())->addWidget(notesColumn_, 1);
}

void WorkWindow::buildVideoStageColumn() {
    videoColumn_ = new QWidget(this);
    videoColumn_->setObjectName(QStringLiteral("PresentationStageColumn"));
    videoColumn_->setAttribute(Qt::WA_StyledBackground, true);
    videoColumn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* videoColumnLayout = new QVBoxLayout(videoColumn_);
    videoColumnLayout->setContentsMargins(0, 0, 0, 0);
    videoColumnLayout->setSpacing(8);

    buildPresentationBanner(videoColumnLayout);

    videoPlayer_ = new VideoPlayer(videoColumn_);
    applyVideoColumnFloor();
    videoColumnLayout->addWidget(videoPlayer_, 1);
    tagToast_ = new TagToastOverlay(videoPlayer_->videoFrame());
    tagToast_->trackVideoFrame(videoPlayer_->videoFrame());

    presentationClipBar_ = new ClipTrimBar(videoColumn_);
    videoColumnLayout->addWidget(presentationClipBar_, 0);

    presentationBanner_->hide();
    presentationClipBar_->hide();
}

void WorkWindow::buildPresentationBanner(QVBoxLayout* videoColumnLayout) {
    presentationBanner_ = new QWidget(videoColumn_);
    presentationBanner_->setObjectName(QStringLiteral("PresentationBanner"));
    presentationBanner_->setAttribute(Qt::WA_StyledBackground, true);
    auto* bannerLayout = new QVBoxLayout(presentationBanner_);
    bannerLayout->setContentsMargins(12, 6, 12, 6);
    bannerLayout->setSpacing(1);

    presentationEventLabel_ = new QLabel(presentationBanner_);
    presentationEventLabel_->setObjectName(QStringLiteral("PresentationEventLabel"));
    presentationEventLabel_->setWordWrap(true);
    bannerLayout->addWidget(presentationEventLabel_);

    presentationContextLabel_ = new QLabel(presentationBanner_);
    presentationContextLabel_->setObjectName(QStringLiteral("PresentationContextLabel"));
    presentationContextLabel_->setWordWrap(true);
    bannerLayout->addWidget(presentationContextLabel_);

    presentationNoteLabel_ = new QLabel(presentationBanner_);
    presentationNoteLabel_->setObjectName(QStringLiteral("PresentationNoteLabel"));
    presentationNoteLabel_->setWordWrap(true);
    presentationNoteLabel_->hide();
    bannerLayout->addWidget(presentationNoteLabel_);

    videoColumnLayout->addWidget(presentationBanner_, 0);
}

void WorkWindow::buildWorkSideStack() {
    workSideStack_ = new QStackedWidget(this);
    workSideStack_->addWidget(taggingSideColumn_);
    workSideStack_->addWidget(statsWindow_);
    presentationPanel_ = new PresentationPanel(this);
    presentationPanel_->setExportEnabled(false);
    workSideStack_->addWidget(presentationPanel_);
}

void WorkWindow::assembleWorkSplitters(QVBoxLayout* contentAreaLayout) {
    workTagsNotesSplitter_ = new QSplitter(Qt::Horizontal, this);
    workTagsNotesSplitter_->setObjectName(QStringLiteral("WorkTagsNotesSplitter"));
    workTagsNotesSplitter_->setChildrenCollapsible(false);
    workTagsNotesSplitter_->setHandleWidth(6);
    workTagsNotesSplitter_->addWidget(tagsSection_);
    workTagsNotesSplitter_->setStretchFactor(0, 1);
    tagsSection_->setMinimumWidth(160);

    videoAndTagsSplitter_ = new QSplitter(Qt::Vertical, this);
    // Object name stays WorkLeftSplitter so the splitter QSS keeps matching.
    videoAndTagsSplitter_->setObjectName(QStringLiteral("WorkLeftSplitter"));
    videoAndTagsSplitter_->setChildrenCollapsible(false);
    videoAndTagsSplitter_->setHandleWidth(6);
    videoAndTagsSplitter_->addWidget(videoColumn_);
    videoAndTagsSplitter_->addWidget(workTagsNotesSplitter_);
    videoAndTagsSplitter_->setStretchFactor(0, 5);
    videoAndTagsSplitter_->setStretchFactor(1, 3);

    buildWorkSideStack();

    workOuterSplitter_ = new QSplitter(Qt::Horizontal, this);
    workOuterSplitter_->setObjectName(QStringLiteral("PresentationSplitter"));
    workOuterSplitter_->setChildrenCollapsible(false);
    workOuterSplitter_->setHandleWidth(6);
    workOuterSplitter_->setAttribute(Qt::WA_StyledBackground, true);
    workOuterSplitter_->addWidget(workSideStack_);
    workOuterSplitter_->addWidget(videoAndTagsSplitter_);
    workOuterSplitter_->setStretchFactor(0, 0);
    workOuterSplitter_->setStretchFactor(1, 4);

    for (QSplitter* splitter : {workOuterSplitter_, videoAndTagsSplitter_, workTagsNotesSplitter_}) {
        splitter->setAttribute(Qt::WA_StyledBackground, true);
    }

    contentAreaLayout->addWidget(workOuterSplitter_, 1);
    connect(workOuterSplitter_, &QSplitter::splitterMoved, this,
            &WorkWindow::enforceSidePanelWidthLimits);
    workOuterSplitter_->hide();
}

void WorkWindow::hideChromeUntilVideoOpens() {
    if (videoPlayer_) videoPlayer_->setControlsVisible(false);
    if (modeTaggingButton_) modeTaggingButton_->hide();
    if (modeAnalyzingButton_) modeAnalyzingButton_->hide();
    if (modePresentingButton_) modePresentingButton_->hide();
    refreshVoiceCommandAvailability();
}

void WorkWindow::buildPresentationUi() {
    presentationQueue_ = new PresentationQueue(this);
    presentationPlaybackController_->setPresentationQueue(presentationQueue_);
    presentationPlaybackController_->setPresentationClipBar(presentationClipBar_);
    presentationPlaybackController_->setPresentationPanel(presentationPanel_);
    presentationPlaybackController_->setStageLabels(presentationEventLabel_,
                                                    presentationContextLabel_,
                                                    presentationNoteLabel_);
    wirePresentationPanelSignals();
    presentationPlaybackController_->wirePresentationQueueSignals();
    presentationPlaybackController_->wirePresentationClipBarSignals();
}

void WorkWindow::wirePresentationPanelSignals() {
    connect(presentationPanel_, &PresentationPanel::selectedTagIndexesChanged, this,
            &WorkWindow::onPresentationSelectionChanged);
    connect(presentationPanel_, &PresentationPanel::clipActivated, this,
            &WorkWindow::onPresentationClipActivated);
    connect(presentationPanel_, &PresentationPanel::currentClipLeadLagEdited, this,
            &WorkWindow::onPresentationLeadLagEdited);
    connect(presentationPanel_, &PresentationPanel::applyLeadLagToAllRequested, this,
            &WorkWindow::onPresentationApplyLeadLagToAll);
    connect(presentationPanel_, &PresentationPanel::showNotesToggled, this,
            &WorkWindow::onPresentationShowNotesToggled);
    connect(presentationPanel_, &PresentationPanel::exportRequested, this,
            &WorkWindow::onPresentationExportRequested);
    connect(presentationPanel_, &PresentationPanel::exportClipRequested, this,
            &WorkWindow::onPresentationExportClipRequested);
}

void WorkWindow::wireSignals() {
    wireGameSetupSignals();
    wireVideoChromeSignals();
    wireGameControlsSignals();
    wireTagsTableSignals();
    wireModeToggleSignals();
    wireNotesSignals();
    wireTagsTableActionSignals();
    installModeAndStatsShortcuts();
    wireApplicationLanguageSignals();
    wirePlaybackAndTemporaryDirectorySignals();
    installTagEditShortcuts();
    wireApplicationFocusSignals();
}

void WorkWindow::wireGameSetupSignals() {
    if (gameSetupWidget_) {
        connect(gameSetupWidget_, &GameSetupWindow::gameSetupConfirmed, this, &WorkWindow::onGameSetupConfirmed);
        connect(gameSetupWidget_, &GameSetupWindow::cancelled, this, &WorkWindow::onGameSetupCancelled);
    }
}

void WorkWindow::wireVideoChromeSignals() {
    // Video file management
    connect(replaceVideoAction_, &QAction::triggered, this, &WorkWindow::onReplaceVideo);
    connect(closeVideoAction_, &QAction::triggered, this, &WorkWindow::onCloseVideo);

    // Connect VideoPlayer's videoClosed signal to WorkWindow's signal
    connect(videoPlayer_, &VideoPlayer::videoClosed, this, &WorkWindow::videoClosed);
    connect(videoMuteButton_, &QToolButton::clicked, this, &WorkWindow::toggleVideoMuteFromToolbar);
    connect(videoPlayer_, &VideoPlayer::muteStateChanged, this, &WorkWindow::updateVideoMuteButton);
    connect(videoPlayer_, &VideoPlayer::muteToolbarFlashRequested, this, &WorkWindow::flashVideoMuteButton);

    connect(importXmlAction_, &QAction::triggered, this, &WorkWindow::onImportXml);
    connect(exportXmlAction_, &QAction::triggered, this, &WorkWindow::onExportXml);
    connect(clipDurationSettingsAction_, &QAction::triggered, this,
            &WorkWindow::onClipDurationSettings);
    connect(editGameControlsAction_, &QAction::triggered, this, &WorkWindow::onEditGameControls);
    connect(reduceMotionAction_, &QAction::toggled, this, [](bool checked) {
        Motion::setReducedMotionPreferred(checked);
    });
}

void WorkWindow::toggleVideoMuteFromToolbar() {
    if (videoPlayer_) videoPlayer_->toggleMuteWithControlFlash();
}

void WorkWindow::wireGameControlsSignals() {
    // GameControls -> capture timestamp and store tags
    connect(gameControls_, &GameControls::mainEventTimestampCaptured, this,
            &WorkWindow::rememberCapturedMainEvent);

    if (gameControls_) {
        connect(gameControls_, &GameControls::gameStartRequested, this,
                &WorkWindow::onGameStartRequested);
        connect(gameControls_, &GameControls::nextQuarterRequested, this,
                &WorkWindow::onNextQuarterRequested);
        connect(gameControls_, &GameControls::editGameControlsRequested, this,
                &WorkWindow::onEditGameControls);
    }

    connect(gameControls_, &GameControls::tagSequenceAdvanced, this, &WorkWindow::showTagSequenceStep);
    connect(gameControls_, &GameControls::tagSequenceDismissed, this, &WorkWindow::dismissTagSequenceToast);
    connect(gameControls_, &GameControls::tagCommitted, this, &WorkWindow::commitTagFromGameControls);
    connect(gameControls_, &GameControls::tagSequenceAdvanced, this, [this]() {
        if (voiceCommandController_) voiceCommandController_->refreshVocabulary();
    });
    connect(gameControls_, &GameControls::tagSequenceDismissed, this, [this]() {
        if (voiceCommandController_) voiceCommandController_->refreshVocabulary();
    });
    connect(gameControls_, &GameControls::tagCommitted, this, [this]() {
        if (voiceCommandController_) voiceCommandController_->refreshVocabulary();
    });
}

void WorkWindow::rememberCapturedMainEvent(const QString& mainEvent) {
    if (!videoPlayer_) return;
    const qint64 markMs = pendingVoiceMarkMs_.has_value() ? *pendingVoiceMarkMs_
                                                         : videoPlayer_->positionShownForTaggingMs();
    pendingVoiceMarkMs_.reset();
    capturedMainEvent_ = CapturedMainEvent{mainEvent, markMs};
}

void WorkWindow::showTagSequenceStep(const QString& shortcutKey, const QString& stepLabel,
                                    const QColor& teamColor, bool chainOpen, bool startsChain,
                                    EventCatalog::EventId stepEventId) {
    if (!tagToast_) return;
    const EventLabelOverrides::Table overrides =
        tagSession_ ? tagSession_->eventLabelOverrides() : EventLabelOverrides::Table{};
    QString displayLabel = EventLabelResolver::labelForId(stepEventId, overrides);
    if (displayLabel.isEmpty()) displayLabel = AppLocale::trEvent(stepLabel);
    if (startsChain) {
        tagToast_->beginEvent(shortcutKey, displayLabel, teamColor, chainOpen);
    } else {
        tagToast_->appendFollowUp(displayLabel, chainOpen);
    }
}

void WorkWindow::dismissTagSequenceToast() {
    if (tagToast_) tagToast_->dismissImmediately();
}

void WorkWindow::commitTagFromGameControls(const QString& mainEvent, const QString& followUpEvent) {
    if (!videoPlayer_) return;

    qint64 markMs = videoPlayer_->positionShownForTaggingMs();
    if (capturedMainEvent_ && capturedMainEvent_->event == mainEvent) {
        markMs = capturedMainEvent_->markMs;
    }
    capturedMainEvent_.reset();

    if (!tagSession_) return;
    const PendingTagPeriodAndTeam context = pendingTagPeriodAndTeam();
    TagSession::GameTag tag;
    const TagEvent::MainEventKey key = TagEvent::keyFromCanonicalName(mainEvent);
    tag.setMainEventKey(key);
    const std::optional<TagEvent::FollowUpChain> parsedFollowUps =
        TagEvent::parseLegacyFollowUpPayload(key.id, followUpEvent, tagSession_->homeTeamName(),
                                             tagSession_->awayTeamName());
    if (parsedFollowUps.has_value()) {
        tag.setFollowUpChain(*parsedFollowUps);
    } else {
        Q_ASSERT_X(false, "WorkWindow::commitTagFromGameControls",
                   "follow-up payload is not in the catalog");
    }
    tag.markMs = markMs;
    tag.period = context.period;
    tag.team = TagSession::teamSideKey(context.team);
    // tag.startMs / tag.endMs left at 0 so TagSession::addTag seeds them from EventDefaults.
    tagSession_->addTag(tag);
}

void WorkWindow::wireTagsTableSignals() {
    connect(tagsTable_, &QTableView::doubleClicked, this, &WorkWindow::seekVideoFromTagsTableIndex);
    connect(tagsTable_, &QAbstractItemView::activated, this, &WorkWindow::seekVideoFromTagsTableIndex);
    connect(tagsTable_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            &WorkWindow::onTagsTableCurrentChanged);
}

void WorkWindow::seekVideoFromTagsTableIndex(const QModelIndex& index) {
    if (index.isValid()) seekVideoToTagsTableRow(index.row());
}

void WorkWindow::onTagsTableCurrentChanged(const QModelIndex& current, const QModelIndex& previous) {
    if (current == previous) return;
    onTagSelectionChanged();
}

void WorkWindow::wireModeToggleSignals() {
    connect(modeTaggingButton_, &QToolButton::clicked, this, &WorkWindow::onModeToggled);
    connect(modeAnalyzingButton_, &QToolButton::clicked, this, &WorkWindow::onModeToggled);
    connect(modePresentingButton_, &QToolButton::clicked, this, &WorkWindow::onModeToggled);
}

void WorkWindow::wireNotesSignals() {
    notesController_->wireEditorSignals();
}

void WorkWindow::wireTagsTableActionSignals() {
    tagsTableController_->wireFilterSignals();
    connect(statsWindow_, &StatsWindow::filterByEventPathRequested, tagsTableController_.get(),
            &TagsTableController::onFilterByEventPathRequested);
    connect(undoLastTagButton_, &QToolButton::clicked, this, &WorkWindow::onUndoLastTag);
}

void WorkWindow::installModeAndStatsShortcuts() {
    auto* modeAction = new QAction(this);
    modeAction->setShortcut(QKeySequence(Qt::Key_M));
    modeAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(modeAction, &QAction::triggered, this, &WorkWindow::cycleWorkMode);
    addAction(modeAction);

    statsOverlayAction_ = new QAction(this);
    statsOverlayAction_->setShortcut(QKeySequence(Qt::Key_Comma));
    statsOverlayAction_->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(statsOverlayAction_, &QAction::triggered, this, &WorkWindow::showStatsOverlay);
    addAction(statsOverlayAction_);
}

void WorkWindow::cycleWorkMode() {
    setMode(nextModeInCycle(mode_));
}

void WorkWindow::wireApplicationLanguageSignals() {
    connect(&LocaleNotifier::instance(), &LocaleNotifier::languageChanged, this,
            &WorkWindow::onApplicationLanguageChanged);
}

void WorkWindow::wirePlaybackAndTemporaryDirectorySignals() {
    connect(videoPlayer_, &VideoPlayer::positionChangedMs, this, &WorkWindow::onVideoPositionChanged);
    connect(videoPlayer_, &VideoPlayer::durationChangedMs, this, &WorkWindow::onVideoDurationChanged);
    if (TimelineBar* timeline = videoPlayer_->timelineBar()) {
        connect(timeline, &TimelineBar::taggingPositionChanged, this, [this](qint64 positionMs) {
            tagsTableController_->updatePlayheadHighlight(positionMs);
        });
    }
    playbackTemporaryDirectoryController_->setVideoPlayer(videoPlayer_);
    notesController_->setVideoPlayer(videoPlayer_);
    tagsTableController_->setVideoPlayer(videoPlayer_);
    presentationPlaybackController_->setVideoPlayer(videoPlayer_);
}

void WorkWindow::onVideoPositionChanged(qint64 positionMs) {
    const qint64 taggingPositionMs =
        videoPlayer_ ? videoPlayer_->positionShownForTaggingMs() : positionMs;
    tagsTableController_->updatePlayheadHighlight(taggingPositionMs);
    // Presentation pauses from the decoder clock. A scrub preview must not end a clip early.
    presentationPlaybackController_->updatePresentationPlayhead(positionMs);
}

void WorkWindow::onVideoDurationChanged(qint64 durationMs) {
    if (presentationQueue_) presentationQueue_->setVideoDurationMs(durationMs);
}

void WorkWindow::installTagEditShortcuts() {
    // Backspace to delete selected tag
    auto* deleteTagAction = new QAction(this);
    deleteTagAction->setShortcut(QKeySequence(Qt::Key_Backspace));
    deleteTagAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(deleteTagAction, &QAction::triggered, this, &WorkWindow::onDeleteSelectedTag);
    addAction(deleteTagAction);

    // Ctrl+Z to undo last tag (remove most recent)
    auto* undoTagAction = new QAction(this);
    undoTagAction->setShortcut(QKeySequence::Undo);
    undoTagAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(undoTagAction, &QAction::triggered, this, &WorkWindow::onUndoLastTag);
    addAction(undoTagAction);
}

void WorkWindow::wireApplicationFocusSignals() {
    if (QApplication* application = qobject_cast<QApplication*>(QApplication::instance())) {
        connect(application, &QApplication::focusChanged, this, &WorkWindow::onApplicationFocusWidgetChanged);
    }
    refreshPlaybackShortcutFocusGate();
}


namespace {

VideoOpenStage::Action flightActionForStage(VideoOpenStage::Stage stage) {
    if (stage == VideoOpenStage::Stage::VideoOpen ||
        stage == VideoOpenStage::Stage::Replacing) {
        return VideoOpenStage::Action::BeginReplace;
    }
    return VideoOpenStage::Action::BeginPreparation;
}

}  // namespace

void WorkWindow::captureSettledVideoSnapshot() {
    SettledVideoSnapshot snapshot;
    snapshot.valid = true;
    snapshot.sourceVideoPath = sourceVideoPath_;
    snapshot.matchSourcePaths = matchSourcePaths_;
    snapshot.exportDefaultDirectoryPath = exportDefaultDirectoryPath_;
    snapshot.contentStackIndex = contentStack_ ? contentStack_->currentIndex() : 0;
    if (tagSession_ != nullptr) {
        snapshot.metadataCaptured = true;
        snapshot.homeTeamName = tagSession_->homeTeamName();
        snapshot.awayTeamName = tagSession_->awayTeamName();
        snapshot.homeTeamColor = tagSession_->homeTeamColor();
        snapshot.awayTeamColor = tagSession_->awayTeamColor();
        snapshot.gameDate = tagSession_->gameDate();
        snapshot.homeAbbrev = tagSession_->homeAbbrev();
        snapshot.awayAbbrev = tagSession_->awayAbbrev();
    }
    settledVideoSnapshot_ = snapshot;
}

/// Abandon effect of commitVideoStage. Not a second entry point.
void WorkWindow::restoreSettledVideoSnapshot() {
    if (!settledVideoSnapshot_.valid) {
        sourceVideoPath_.clear();
        matchSourcePaths_.clear();
        exportDefaultDirectoryPath_.clear();
        settledVideoSnapshot_ = {};
        return;
    }

    sourceVideoPath_ = settledVideoSnapshot_.sourceVideoPath;
    matchSourcePaths_ = settledVideoSnapshot_.matchSourcePaths;
    exportDefaultDirectoryPath_ = settledVideoSnapshot_.exportDefaultDirectoryPath;
    if (contentStack_ != nullptr) {
        contentStack_->setCurrentIndex(settledVideoSnapshot_.contentStackIndex);
    }
    if (settledVideoSnapshot_.metadataCaptured && tagSession_ != nullptr) {
        tagSession_->setGameTeams(settledVideoSnapshot_.homeTeamName,
                                  settledVideoSnapshot_.awayTeamName,
                                  settledVideoSnapshot_.homeTeamColor,
                                  settledVideoSnapshot_.awayTeamColor);
        tagSession_->setGameMetadata(settledVideoSnapshot_.gameDate,
                                     settledVideoSnapshot_.homeAbbrev,
                                     settledVideoSnapshot_.awayAbbrev);
    }
    settledVideoSnapshot_ = {};
}

WorkWindow::VideoStageCommitResult WorkWindow::commitVideoStage(
    VideoOpenStage::Action action, const VideoStageInput& input) {
    const VideoOpenStage::Result reduced = VideoOpenStage::reduce(workStage_, action);
    if (!reduced.accepted) {
        qWarning("WorkWindow: refused video transition %s from %s",
                 VideoOpenStage::actionName(action),
                 VideoOpenStage::stageName(workStage_));
        Q_ASSERT_X(false, "WorkWindow::commitVideoStage", "illegal video stage transition");
        return {};
    }

    const VideoOpenStage::Stage previousStage = workStage_;
    const bool enteringFlight =
        (previousStage == VideoOpenStage::Stage::NoVideo &&
         reduced.stage == VideoOpenStage::Stage::Preparing) ||
        (previousStage == VideoOpenStage::Stage::VideoOpen &&
         reduced.stage == VideoOpenStage::Stage::Replacing);
    if (enteringFlight) {
        captureSettledVideoSnapshot();
    }

    VideoStageCommitResult result;
    result.accepted = true;
    switch (action) {
    case VideoOpenStage::Action::BeginPreparation:
    case VideoOpenStage::Action::BeginReplace:
        pendingMatchSourcePaths_ = input.pendingMatchSourcePaths;
        pendingMetadataConfirmed_ = input.pendingMetadataConfirmed;
        if (input.updateExportDirectory) {
            exportDefaultDirectoryPath_ = input.exportDirectory;
        }
        break;
    case VideoOpenStage::Action::CommitOpened:
        if (!pendingMatchSourcePaths_.isEmpty()) {
            matchSourcePaths_ = pendingMatchSourcePaths_;
        } else if (matchSourcePaths_.isEmpty()) {
            matchSourcePaths_ =
                MatchSessionFile::normalizedSourcePaths(QStringList{input.sourceVideoPath});
        }
        result.keepMetadata = pendingMetadataConfirmed_;
        pendingMatchSourcePaths_.clear();
        pendingMetadataConfirmed_ = false;
        sourceVideoPath_ = input.sourceVideoPath;
        settledVideoSnapshot_ = {};
        break;
    case VideoOpenStage::Action::Close:
        sourceVideoPath_.clear();
        matchSourcePaths_.clear();
        pendingMatchSourcePaths_.clear();
        pendingMetadataConfirmed_ = false;
        exportDefaultDirectoryPath_.clear();
        settledVideoSnapshot_ = {};
        break;
    case VideoOpenStage::Action::AbandonFailedOpen:
        restoreSettledVideoSnapshot();
        pendingMatchSourcePaths_.clear();
        pendingMetadataConfirmed_ = false;
        break;
    }

    workStage_ = reduced.stage;
    emit workStageChanged();
    applyVideoCommandAvailability();
    return result;
}

void WorkWindow::closeVideoAfterExportCheck() {
    ++playbackPreparationGeneration_;
    ++videoConcatenationGeneration_;
    saveOpenMatchSession();
    commitVideoStage(VideoOpenStage::Action::Close, {});
    showSessionFileWarning(false);
    if (tagToast_) tagToast_->dismissImmediately();
    capturedMainEvent_.reset();
    if (tagSession_) tagSession_->clear();
    if (telestrationSession_) telestrationSession_->clear();
    if (tagsModel_) tagsModel_->setRows({});
    if (gameControls_) gameControls_->setTeamSide(TagSession::TeamSide::Unspecified);
    if (videoPlayer_) videoPlayer_->setControlsVisible(false);
    setVideoMuteButtonEnabled(false);
    pendingVoiceMarkMs_.reset();
    refreshVoiceCommandAvailability();
    updateVideoMuteButton(false);
    if (gameControls_) gameControls_->resetGameTimeState();
    if (workOuterSplitter_) workOuterSplitter_->hide();
    if (modeTaggingButton_) modeTaggingButton_->hide();
    if (modeAnalyzingButton_) modeAnalyzingButton_->hide();
    if (modePresentingButton_) modePresentingButton_->hide();
    if (presentationQueue_) presentationQueue_->clear();
    presentationPlaybackController_->resetPresentationForVideoChange();
    releaseTransientResources();
    emit videoClosed();
    refreshPlaybackShortcutFocusGate();
}

void WorkWindow::abandonFailedVideoOpen() {
    commitVideoStage(VideoOpenStage::Action::AbandonFailedOpen, {});
    notesController_->resumeNoteDebounceTimers();
}

void WorkWindow::applyVideoCommandAvailability() {
    const bool allowed = videoImportAndExportAllowed();
    if (importXmlAction_) importXmlAction_->setEnabled(allowed);
    if (exportXmlAction_) exportXmlAction_->setEnabled(allowed);
    if (presentationPanel_) presentationPanel_->setExportEnabled(allowed);
    refreshVoiceCommandAvailability();
}

void WorkWindow::refreshVoiceCommandAvailability() {
    const bool videoOpen = hasOpenVideo();
    if (voiceCommandBar_) voiceCommandBar_->setVideoOpen(videoOpen);
    if (voiceCommandController_) voiceCommandController_->refreshVocabulary();
}

bool WorkWindow::voiceCommandsAreAllowed() const {
    if (!hasOpenVideo()) return false;
    if (QApplication::applicationState() != Qt::ApplicationActive) return false;
    if (QApplication::activeModalWidget() != nullptr) return false;
    if (TextInputFocus::widgetIsTextInput(QApplication::focusWidget())) return false;
    return true;
}

bool WorkWindow::taggingSurfaceIsActive() const {
    return voiceCommandsAreAllowed() && mode_ == Mode::Tagging && gameControls_ &&
           gameControls_->isVisible();
}

bool WorkWindow::playbackSurfaceIsActive() const {
    return voiceCommandsAreAllowed() && videoPlayer_ && videoPlayer_->hasPlayableMedia();
}

bool WorkWindow::playbackIsPlaying() const {
    return videoPlayer_ && videoPlayer_->isPlaying();
}

qint64 WorkWindow::currentTaggingPositionMs() const {
    return videoPlayer_ ? videoPlayer_->positionShownForTaggingMs() : 0;
}

qint64 WorkWindow::currentHostTimeMs() const { return voiceHostTimeMs(); }

void WorkWindow::setPendingVoiceMarkMs(qint64 markMs) { pendingVoiceMarkMs_ = markMs; }

void WorkWindow::clearPendingVoiceMarkMs() { pendingVoiceMarkMs_.reset(); }

EventLabelOverrides::Table WorkWindow::labelOverrides() const {
    return tagSession_ ? tagSession_->eventLabelOverrides() : EventLabelOverrides::Table{};
}

bool WorkWindow::followUpFlowIsOpen() const {
    return gameControls_ && gameControls_->followUpFlowIsOpen();
}

QStringList WorkWindow::visibleFollowUpCanonicalNames() const {
    return gameControls_ ? gameControls_->visibleFollowUpCanonicalNames() : QStringList{};
}

bool WorkWindow::activateMainEvent(EventCatalog::EventId eventId) {
    return gameControls_ && gameControls_->activateMainEvent(eventId);
}

bool WorkWindow::activateFollowUp(const QString& canonicalName) {
    return gameControls_ && gameControls_->activateFollowUp(canonicalName);
}

bool WorkWindow::activateStartGame() {
    if (!gameControls_ || !tagSession_) return false;
    if (tagSession_->quarterPhase() != TagSession::QuarterPhase::NotStarted) return false;
    return gameControls_->activatePeriodAdvance();
}

bool WorkWindow::activateNextQuarter() {
    if (!gameControls_ || !tagSession_) return false;
    if (tagSession_->quarterPhase() != TagSession::QuarterPhase::QuarterInProgress) return false;
    return gameControls_->activatePeriodAdvance();
}

bool WorkWindow::cancelFollowUpFlow() {
    return gameControls_ && gameControls_->cancelFollowUpFlowFromVoice();
}

bool WorkWindow::play() {
    if (!playbackSurfaceIsActive()) return false;
    videoPlayer_->playWithControlFlash();
    return true;
}

bool WorkWindow::pause() {
    if (!playbackSurfaceIsActive()) return false;
    videoPlayer_->pauseWithControlFlash();
    return true;
}

bool WorkWindow::seekSmallBackward() {
    if (!playbackSurfaceIsActive()) return false;
    videoPlayer_->seekSmallBackwardWithControlFlash();
    return true;
}

bool WorkWindow::seekSmallForward() {
    if (!playbackSurfaceIsActive()) return false;
    videoPlayer_->seekSmallForwardWithControlFlash();
    return true;
}

bool WorkWindow::seekBigBackward() {
    if (!playbackSurfaceIsActive()) return false;
    videoPlayer_->seekBigBackwardWithControlFlash();
    return true;
}

bool WorkWindow::seekBigForward() {
    if (!playbackSurfaceIsActive()) return false;
    videoPlayer_->seekBigForwardWithControlFlash();
    return true;
}

void WorkWindow::showTeamSetupForVideo(const QString& filePath, const QStringList& sourceVideoPaths) {
    if (!gameSetupWidget_ || !contentStack_) return;
    gameSetupWidget_->setVideoPath(filePath);
    const QStringList sources = sourceVideoPaths.isEmpty() ? QStringList{filePath} : sourceVideoPaths;
    VideoStageInput input;
    input.pendingMatchSourcePaths = MatchSessionFile::normalizedSourcePaths(sources);
    input.pendingMetadataConfirmed = false;
    if (!commitVideoStage(flightActionForStage(workStage_), input).accepted) return;
    const MatchSessionFile::LoadResult loaded =
        MatchSessionFile::loadForSources(pendingMatchSourcePaths_);
    if (loaded.status == MatchSessionFile::LoadStatus::Loaded) {
        const MatchSessionFile::Document& document = loaded.document;
        gameSetupWidget_->setTeamDefaults(document.homeTeamName, document.awayTeamName,
                                          document.homeTeamColor, document.awayTeamColor);
        gameSetupWidget_->setMetadataDefaults(document.gameDate, document.homeAbbrev,
                                              document.awayAbbrev);
    } else {
        gameSetupWidget_->setTeamDefaults(QString(), QString(), QString(), QString());
        gameSetupWidget_->setMetadataDefaults(QDate::currentDate(), QString(), QString());
        gameSetupWidget_->beginMetadataSuggestion(sourceVideoPaths);
    }
    contentStack_->setCurrentIndex(0);
    gameSetupWidget_->setInitialFocus();
    refreshPlaybackShortcutFocusGate();
}

void WorkWindow::onGameSetupConfirmed(const QString& filePath,
                                       const QString& homeName, const QString& awayName,
                                       const QString& homeColor, const QString& awayColor,
                                       const QDate& gameDate,
                                       const QString& homeAbbrev,
                                       const QString& awayAbbrev) {
    if (VideoConcatenator* pendingConcatenator = playbackTemporaryDirectoryController_->pendingConcatenator()) {
        notesController_->suspendNoteDebounceTimers();
        pendingConcatenator->waitWithProgress(
            this,
            [this, filePath, homeName, awayName, homeColor, awayColor, gameDate, homeAbbrev, awayAbbrev](
                bool concatOk) {
                VideoConcatenator* concatenator =
                    playbackTemporaryDirectoryController_->pendingConcatenator();
                const QString errorMessage = concatenator ? concatenator->errorMessage() : QString();
                if (!concatOk) {
                    abortVideoOpen(errorMessage);
                    return;
                }
                playbackTemporaryDirectoryController_->cleanupPendingConcatenation();
                applyConfirmedGameSetup(filePath, homeName, awayName, homeColor, awayColor,
                                        gameDate, homeAbbrev, awayAbbrev);
            });
        return;
    }

    applyConfirmedGameSetup(filePath, homeName, awayName, homeColor, awayColor,
                            gameDate, homeAbbrev, awayAbbrev);
}

void WorkWindow::applyConfirmedGameSetup(const QString& filePath,
                                         const QString& homeName, const QString& awayName,
                                         const QString& homeColor, const QString& awayColor,
                                         const QDate& gameDate,
                                         const QString& homeAbbrev,
                                         const QString& awayAbbrev) {
    VideoStageInput input;
    input.pendingMatchSourcePaths = pendingMatchSourcePaths_;
    input.pendingMetadataConfirmed = true;
    if (!commitVideoStage(flightActionForStage(workStage_), input).accepted) return;
    if (tagSession_) {
        tagSession_->setGameTeams(homeName, awayName, homeColor, awayColor);
        tagSession_->setGameMetadata(gameDate, homeAbbrev, awayAbbrev);
    }
    if (contentStack_) contentStack_->setCurrentIndex(1);
    loadVideoFromFile(filePath);
}

void WorkWindow::onGameStartRequested() {
    // Returning here leaves the panel where it is. The panel does not advance
    // until the session emits quarterPhaseChanged.
    if (!videoPlayer_ || !tagSession_) return;
    const qint64 markMs = pendingVoiceMarkMs_.has_value() ? *pendingVoiceMarkMs_
                                                         : videoPlayer_->positionShownForTaggingMs();
    pendingVoiceMarkMs_.reset();
    tagSession_->startGame(markMs);
}

void WorkWindow::onNextQuarterRequested() {
    if (!videoPlayer_ || !tagSession_) return;
    const qint64 markMs = pendingVoiceMarkMs_.has_value() ? *pendingVoiceMarkMs_
                                                         : videoPlayer_->positionShownForTaggingMs();
    pendingVoiceMarkMs_.reset();
    tagSession_->advanceQuarter(markMs);
}

void WorkWindow::onGameSetupCancelled() {
    onCloseVideo();
}

void WorkWindow::loadVideoFromFile(const QString& filePath) {
    if (filePath.isEmpty()) return;

    VideoStageInput input;
    if (pendingMatchSourcePaths_.isEmpty() && matchSourcePaths_.isEmpty()) {
        input.pendingMatchSourcePaths =
            MatchSessionFile::normalizedSourcePaths(QStringList{filePath});
        input.pendingMetadataConfirmed = false;
    } else {
        input.pendingMatchSourcePaths = pendingMatchSourcePaths_;
        input.pendingMetadataConfirmed = pendingMetadataConfirmed_;
    }
    if (!commitVideoStage(flightActionForStage(workStage_), input).accepted) return;

    ++playbackPreparationGeneration_;
    activePlaybackPreparer_.reset();
    activePlaybackPrepDirectory_.reset();
    notesController_->suspendNoteDebounceTimers();

    if (!PlaybackVideoPreparer::requiresTranscodeForPlayback(filePath)) {
        finishOpeningVideo(filePath, filePath);
        if (workStage_ == VideoOpenStage::Stage::VideoOpen) {
            playbackTemporaryDirectoryController_->releasePlaybackPrepTemporaryDirectory();
        }
        return;
    }

    auto tempDir = std::make_unique<QTemporaryDir>();
    if (!tempDir->isValid()) {
        abortVideoOpen(AppLocale::trUi("playback_prep.error_failed"));
        return;
    }

    const int generation = playbackPreparationGeneration_;
    activePlaybackPrepDirectory_ = std::move(tempDir);
    activePlaybackPreparer_ = std::make_unique<PlaybackVideoPreparer>();
    PlaybackVideoPreparer* preparer = activePlaybackPreparer_.get();
    preparer->startPreparation(filePath, activePlaybackPrepDirectory_->path());
    preparer->waitWithProgress(this, [this, filePath, generation](bool prepOk) {
        if (generation != playbackPreparationGeneration_) return;
        const QString errorMessage = activePlaybackPreparer_
            ? activePlaybackPreparer_->errorMessage()
            : QString();
        const QString preparedPath = activePlaybackPreparer_
            ? activePlaybackPreparer_->outputPath()
            : QString();
        std::unique_ptr<QTemporaryDir> preparedDirectory = std::move(activePlaybackPrepDirectory_);
        activePlaybackPreparer_.reset();
        if (!prepOk) {
            abortVideoOpen(errorMessage);
            return;
        }
        playbackTemporaryDirectoryController_->setPlaybackPrepTemporaryDirectory(
            std::move(preparedDirectory));
        finishOpeningVideo(filePath, preparedPath);
    });
}

void WorkWindow::finishOpeningVideo(const QString& filePath, const QString& playbackPath) {
    saveOpenMatchSession();
    VideoStageInput input;
    input.sourceVideoPath = filePath;
    const VideoStageCommitResult committed =
        commitVideoStage(VideoOpenStage::Action::CommitOpened, input);
    if (!committed.accepted) return;
    if (workStage_ != VideoOpenStage::Stage::VideoOpen) return;
    resetSessionForOpenedVideo();
    showPlayerForOpenedVideo(playbackPath);
    if (workStage_ != VideoOpenStage::Stage::VideoOpen) return;
    showWorkChromeForOpenedVideo();
    resetPresentationForOpenedVideo();
    restoreOpenedMatchSession(committed.keepMetadata);
    refreshSurfacesForOpenedVideo();
    if (workStage_ != VideoOpenStage::Stage::VideoOpen) return;
    playbackTemporaryDirectoryController_->releaseConcatenatedDirectoryIfUnneeded(
        filePath, playbackPath);
}

void WorkWindow::resetSessionForOpenedVideo() {
    if (tagToast_) tagToast_->dismissImmediately();
    capturedMainEvent_.reset();
    if (tagSession_) tagSession_->clear();
    if (telestrationSession_) telestrationSession_->clear();
    if (tagsModel_) tagsModel_->setRows({});
}

void WorkWindow::showPlayerForOpenedVideo(const QString& playbackPath) {
    if (!videoPlayer_) return;
    videoPlayer_->loadVideoFromFile(playbackPath);
    videoPlayer_->setControlsVisible(true);
    setVideoMuteButtonEnabled(true);
    refreshVoiceCommandAvailability();
}

void WorkWindow::showWorkChromeForOpenedVideo() {
    if (gameControls_) {
        gameControls_->resetGameTimeState();
        gameControls_->setTeamSide(TagSession::TeamSide::Home);
    }
    if (workOuterSplitter_) {
        workOuterSplitter_->show();
        QTimer::singleShot(0, this, &WorkWindow::applySidePanelCompressedWidth);
    }
    if (modeTaggingButton_) modeTaggingButton_->show();
    if (modeAnalyzingButton_) modeAnalyzingButton_->show();
    if (modePresentingButton_) modePresentingButton_->show();
}

void WorkWindow::resetPresentationForOpenedVideo() {
    if (presentationQueue_) presentationQueue_->clear();
    presentationPlaybackController_->resetPresentationForVideoChange();
    if (presentationPanel_) {
        presentationPanel_->refreshFromSession();
    }
    applyVideoCommandAvailability();
    presentationPlaybackController_->updatePresentationStage();
}

void WorkWindow::refreshSurfacesForOpenedVideo() {
    applyModeChrome();
    if (statsWindow_) statsWindow_->setTagSession(tagSession_);
    tagsTableController_->syncFilterMenu();
    tagsTableController_->refreshTagsTableRows();
    refreshPlaybackShortcutFocusGate();
}

bool WorkWindow::exportXmlAndNotesBeforeReplace() {
    if (!tagSession_ || !exportJobManager_) {
        return false;
    }

    const QString chosenPath = QFileDialog::getSaveFileName(
        this,
        AppLocale::trUi("replace_video.export_dialog_title"),
        suggestedXmlReportPath(),
        AppLocale::trUi("file.xml_filter"));
    if (chosenPath.isEmpty()) {
        return false;
    }

    const QString xmlPath = pathWithXmlSuffix(chosenPath);
    if (!startXmlReportJob(xmlPath,
                           AppLocale::trUi("export.xml_title"),
                           AppLocale::trUi("export.xml_failed"))) {
        return false;
    }
    return writeSessionNotesBesideXml(xmlPath);
}

QString WorkWindow::suggestedXmlReportPath() const {
    const QString baseName = ExportClipBuilder::xmlReportBaseName(tagSession_);
    QString directoryPath = exportDefaultDirectoryPath_.trimmed();
    if (directoryPath.isEmpty()) {
        directoryPath = QFileInfo(sourceVideoPath_).absolutePath();
    }
    return QDir(directoryPath).filePath(baseName + QStringLiteral(".xml"));
}

bool WorkWindow::startXmlReportJob(const QString& outputPath,
                                   const QString& failureTitle,
                                   const QString& emptyErrorFallback) {
    ExportJobRequest request;
    request.format = ExportOutputFormat::Xml;
    request.outputPath = outputPath;
    request.session = captureTagSessionExportData(*tagSession_);

    QString errorMessage;
    if (exportJobManager_->startJob(request, &errorMessage)) return true;

    const QString shownMessage = errorMessage.isEmpty() ? emptyErrorFallback : errorMessage;
    QMessageBox::warning(this, failureTitle, shownMessage);
    return false;
}

bool WorkWindow::writeSessionNotesBesideXml(const QString& xmlPath) {
    const QString notesPath = SessionNotesWriter::notesPathForXmlReport(xmlPath);
    QString errorMessage;
    if (SessionNotesWriter::writeFile(*tagSession_, notesPath, &errorMessage)) return true;
    QMessageBox::warning(this,
                         AppLocale::trUi("replace_video.title"),
                         errorMessage.isEmpty() ? AppLocale::trUi("replace_video.notes_failed")
                                                : errorMessage);
    return false;
}

void WorkWindow::onReplaceVideo() {
    if (!confirmExportAllowsVideoRelease()) return;
    notesController_->flushPendingClipNote();
    notesController_->saveMatchNoteDebounceFired();
    notesController_->suspendNoteDebounceTimers();

    const ReplaceVideoChoice choice = chooseReplaceVideoAction(tagSession_, this);
    if (choice == ReplaceVideoChoice::Cancel) {
        notesController_->resumeNoteDebounceTimers();
        return;
    }
    if (choice == ReplaceVideoChoice::ExportThenContinue && !exportXmlAndNotesBeforeReplace()) {
        notesController_->resumeNoteDebounceTimers();
        return;
    }

    QStringList filePaths = VideoConcatenator::selectVideoFiles(this);
    if (filePaths.isEmpty()) {
        notesController_->resumeNoteDebounceTimers();
        return;
    }

    if (filePaths.size() == 1) {
        replaceOpenVideoWithFile(filePaths.first());
        return;
    }
    replaceOpenVideoWithConcatenation(filePaths);
}

void WorkWindow::replaceOpenVideoWithFile(const QString& filePath) {
    VideoStageInput input;
    input.pendingMatchSourcePaths =
        MatchSessionFile::normalizedSourcePaths(QStringList{filePath});
    input.pendingMetadataConfirmed = false;
    input.updateExportDirectory = true;
    input.exportDirectory = QFileInfo(filePath).absolutePath();
    if (!commitVideoStage(flightActionForStage(workStage_), input).accepted) return;
    playbackTemporaryDirectoryController_->cleanupPendingConcatenation();
    loadVideoFromFile(filePath);
}

void WorkWindow::replaceOpenVideoWithConcatenation(QStringList filePaths) {
    filePaths.sort(Qt::CaseInsensitive);
    if (!VideoConcatenator::showFileOrderDialog(filePaths, this)) {
        notesController_->resumeNoteDebounceTimers();
        return;
    }

    ++videoConcatenationGeneration_;
    activeConcatenator_.reset();
    activeConcatTemporaryDirectory_.reset();

    auto tempDir = std::make_unique<QTemporaryDir>();
    if (!tempDir->isValid()) {
        QMessageBox::warning(this,
                             AppLocale::trUi("app.title"),
                             AppLocale::trUi("concat.error_failed"));
        notesController_->resumeNoteDebounceTimers();
        return;
    }

    VideoStageInput input;
    input.pendingMatchSourcePaths = MatchSessionFile::normalizedSourcePaths(filePaths);
    input.pendingMetadataConfirmed = false;
    input.updateExportDirectory = true;
    input.exportDirectory = QFileInfo(filePaths.first()).absolutePath();
    if (!commitVideoStage(flightActionForStage(workStage_), input).accepted) {
        notesController_->resumeNoteDebounceTimers();
        return;
    }

    const int generation = videoConcatenationGeneration_;
    activeConcatTemporaryDirectory_ = std::move(tempDir);
    activeConcatenator_ = std::make_unique<VideoConcatenator>();
    connect(activeConcatenator_.get(), &VideoConcatenator::runFinished, this,
            [this, generation](const VideoConcatenationResult& result) {
                if (generation != videoConcatenationGeneration_) return;
                std::unique_ptr<QTemporaryDir> finishedDirectory =
                    std::move(activeConcatTemporaryDirectory_);
                activeConcatenator_.reset();
                if (!result.succeeded) {
                    if (!result.errorMessage.isEmpty()) {
                        QMessageBox::warning(this, AppLocale::trUi("app.title"), result.errorMessage);
                    }
                    abandonFailedVideoOpen();
                    return;
                }
                const QString outputPath = result.outputPath;
                setConcatenatedVideoTemporaryDirectory(std::move(finishedDirectory));
                loadVideoFromFile(outputPath);
            },
            Qt::QueuedConnection);
    activeConcatenator_->runWithProgress(
        filePaths, activeConcatTemporaryDirectory_->path(), this);
}

void WorkWindow::onCloseVideo() {
    if (!confirmExportAllowsVideoRelease()) return;
    closeVideoAfterExportCheck();
}

void WorkWindow::onPresentationExportRequested() {
    if (!tagSession_ || !videoImportAndExportAllowed() || !exportJobManager_) return;

    const QVector<PresentationQueue::Clip> queuedClips = copyPresentationQueueClips();
    startPresentationExportForClips(queuedClips);
}

void WorkWindow::onPresentationExportClipRequested(int tagSessionIndex) {
    if (!tagSession_ || !videoImportAndExportAllowed() || !exportJobManager_ || !presentationQueue_) return;
    if (!tagSession_->isValidTagIndex(tagSessionIndex)) return;

    const PresentationQueue::Clip clip = presentationQueue_->clipFromSessionIndex(tagSessionIndex);
    if (clip.tagId == 0) return;

    startPresentationExportForClips({clip});
}

void WorkWindow::startPresentationExportForClips(
    const QVector<PresentationQueue::Clip>& clipsToExport) {
    if (!tagSession_ || !videoImportAndExportAllowed() || !exportJobManager_ || clipsToExport.isEmpty()) return;

    ExportSettingsDialog dialog(
        tagSession_,
        sourceVideoPath_,
        exportDefaultDirectoryPath_,
        clipsToExport,
        exportJobManager_->activeOutputPaths(),
        this);
    dialog.setModal(true);

    if (dialog.exec() != QDialog::Accepted) return;

    const ExportJobRequest request =
        buildPresentationExportRequest(dialog.resultSettings(), clipsToExport);
    QString errorMessage;
    if (!exportJobManager_->startJob(request, &errorMessage)) {
        QMessageBox::warning(this, AppLocale::trUi("export.title"), errorMessage);
    }
}

QVector<PresentationQueue::Clip> WorkWindow::copyPresentationQueueClips() const {
    QVector<PresentationQueue::Clip> queuedClips;
    if (!presentationQueue_) return queuedClips;
    queuedClips.reserve(presentationQueue_->count());
    for (int index = 0; index < presentationQueue_->count(); ++index) {
        queuedClips.append(presentationQueue_->clipAt(index));
    }
    return queuedClips;
}

void WorkWindow::appendRetainedPlaybackDirectories(ExportJobRequest& request) const {
    playbackTemporaryDirectoryController_->appendRetainedPlaybackDirectories(request);
}

ExportJobRequest WorkWindow::buildPresentationExportRequest(
    const ExportSettingsDialog::Result& settings,
    const QVector<PresentationQueue::Clip>& queuedClips) const {
    const ExportClipBuilder::SortOrder sortOrder = settings.sortByTeam
        ? ExportClipBuilder::SortOrder::ByTeamThenChronological
        : ExportClipBuilder::SortOrder::Chronological;
    const QVector<PresentationQueue::Clip> orderedClips =
        ExportClipBuilder::sortedClips(queuedClips, sortOrder);

    ExportClipBuilder::OverlayOptions overlayOptions;
    overlayOptions.language = settings.overlayLanguage;
    overlayOptions.includeBottomOverlay = settings.includeBottomOverlay;
    overlayOptions.includeScoreboardOverlay = settings.includeScoreboardOverlay;
    overlayOptions.includeNotesOverlay = settings.includeNotesOverlay;
    overlayOptions.includeDrawings = settings.includeDrawingsOverlay;
    if (settings.includeDrawingsOverlay && telestrationSession_ != nullptr) {
        overlayOptions.drawings = telestrationSession_->drawings();
    }

    ExportJobRequest request;
    request.format = settings.format;
    request.sourceVideoPath = sourceVideoPath_;
    request.outputPath = settings.outputPath;
    request.clips = ExportClipBuilder::buildClipSegments(tagSession_, orderedClips, overlayOptions);
    request.includeAudioTrack = settings.includeAudioTrack;
    request.includeBrandingOverlay = settings.includeBrandingOverlay;
    request.session = captureTagSessionExportData(*tagSession_);
    appendRetainedPlaybackDirectories(request);
    return request;
}

void WorkWindow::onExportXml() {
    if (!tagSession_ || !videoImportAndExportAllowed() || !exportJobManager_) return;

    if (tagSession_->tags().isEmpty()) {
        QMessageBox::warning(this,
                             AppLocale::trUi("export.xml_title"),
                             AppLocale::trUi("export.no_tags_for_xml"));
        return;
    }

    const QString outputPath = QFileDialog::getSaveFileName(
        this,
        AppLocale::trUi("export.xml_save_dialog_title"),
        suggestedXmlReportPath(),
        AppLocale::trUi("file.xml_filter"));
    if (outputPath.isEmpty()) return;

    startXmlReportJob(outputPath, AppLocale::trUi("export.xml_title"), QString());
}

void WorkWindow::onClipDurationSettings() {
    auto* dialog = new ClipDurationSettingsDialog(tagSession_, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setModal(true);
    connect(&LocaleNotifier::instance(), &LocaleNotifier::languageChanged, dialog,
            &ClipDurationSettingsDialog::applyUiStrings);
    dialog->show();
}

void WorkWindow::onEditGameControls() {
    if (!tagSession_) return;
    auto dialog = makeQtPtr<GameControlsEditorDialog>(tagSession_, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setModal(true);
    dialog->showMaximized();
}

void WorkWindow::onImportXml() {
    if (!xmlImportAvailable()) return;

    const QString filePath = QFileDialog::getOpenFileName(
        this,
        AppLocale::trUi("xml_import.select_file"),
        exportDefaultDirectoryPath_.isEmpty() ? QString() : exportDefaultDirectoryPath_,
        AppLocale::trUi("file.xml_filter"));
    if (filePath.isEmpty()) return;
    importXmlFromFile(filePath);
}

bool WorkWindow::xmlImportAvailable() const {
    return tagSession_ != nullptr && videoPlayer_ != nullptr && videoImportAndExportAllowed();
}

bool WorkWindow::xmlFileDropAllowed() const {
    if (!xmlImportAvailable()) return false;
    return XmlImportDrop::sessionAllowsDrop(true, static_cast<int>(tagSession_->tags().size()));
}

void WorkWindow::installXmlDragWatch() {
    setAcceptDrops(true);
    watchWidgetForXmlDrag(this);
}

void WorkWindow::watchWidgetForXmlDrag(QWidget* widget) {
    if (widget == nullptr) return;
    widget->installEventFilter(this);
    const QList<QWidget*> descendants = widget->findChildren<QWidget*>();
    for (QWidget* descendant : descendants) {
        if (descendant != nullptr) descendant->installEventFilter(this);
    }
}

bool WorkWindow::handleVoiceShortcutEvent(QEvent* event) {
    if (event == nullptr || voiceCommandController_ == nullptr) return false;
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease) return false;

    auto* keyEvent = static_cast<QKeyEvent*>(event);
    const bool chordHeld = keyEvent->modifiers().testFlag(Qt::ControlModifier) &&
                           keyEvent->modifiers().testFlag(Qt::ShiftModifier);
    const bool isVoiceKey = keyEvent->key() == Qt::Key_V;
    const bool modifierReleased =
        keyEvent->key() == Qt::Key_Control || keyEvent->key() == Qt::Key_Shift ||
        keyEvent->key() == Qt::Key_Meta;

    if (event->type() == QEvent::KeyPress) {
        if (!isVoiceKey || !chordHeld) return false;
        if (keyEvent->isAutoRepeat()) return voiceShortcutGestureActive_;
        if (!hasOpenVideo()) return false;
        voiceShortcutGestureActive_ = true;
        voiceShortcutPressTimer_.start();
        const VoiceCommandController::State state = voiceCommandController_->state();
        voiceShortcutStartedListening_ =
            state == VoiceCommandController::State::Idle ||
            state == VoiceCommandController::State::Failed ||
            state == VoiceCommandController::State::PermissionDenied;
        if (voiceShortcutStartedListening_ && voiceCommandsAreAllowed()) {
            voiceCommandController_->beginPushToTalk();
        } else {
            voiceShortcutStartedListening_ = false;
        }
        return true;
    }

    if (!voiceShortcutGestureActive_) return false;
    if (!isVoiceKey && !modifierReleased) return false;
    finishVoiceShortcutGesture();
    return isVoiceKey;
}

void WorkWindow::finishVoiceShortcutGesture() {
    if (!voiceShortcutGestureActive_ || voiceCommandController_ == nullptr) {
        voiceShortcutGestureActive_ = false;
        voiceShortcutStartedListening_ = false;
        return;
    }
    const bool heldLongEnough =
        voiceShortcutPressTimer_.isValid() && voiceShortcutPressTimer_.elapsed() >= 400;
    if (voiceShortcutStartedListening_ && heldLongEnough) {
        voiceCommandController_->endPushToTalk();
    } else if (!voiceShortcutStartedListening_) {
        voiceCommandController_->toggleListening();
    }
    voiceShortcutGestureActive_ = false;
    voiceShortcutStartedListening_ = false;
}

bool WorkWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event == nullptr || watched == nullptr) return false;
    if (handleVoiceShortcutEvent(event)) return true;

    auto* watchedWidget = qobject_cast<QWidget*>(watched);
    if (watched != this && (watchedWidget == nullptr || !isAncestorOf(watchedWidget))) {
        return false;
    }

    if (event->type() == QEvent::ChildAdded) {
        auto* childEvent = static_cast<QChildEvent*>(event);
        if (auto* childWidget = qobject_cast<QWidget*>(childEvent->child())) {
            watchWidgetForXmlDrag(childWidget);
        }
        return false;
    }

    const QEvent::Type eventType = event->type();
    const bool dragEvent = eventType == QEvent::DragEnter || eventType == QEvent::DragMove ||
                           eventType == QEvent::DragLeave || eventType == QEvent::Drop;
    if (!dragEvent) return false;

    auto* widget = qobject_cast<QWidget*>(watched);
    if (widget == nullptr) return false;
    if (widget != this && !isAncestorOf(widget)) return false;
    if (QApplication::activeModalWidget() != nullptr) return false;
    return handleXmlDragEvent(event);
}

bool WorkWindow::handleXmlDragEvent(QEvent* event) {
    if (event->type() == QEvent::DragLeave) {
        const bool claimed = xmlDragClaimed_;
        xmlDragClaimed_ = false;
        setXmlDropHighlightVisible(false);
        return claimed;
    }

    auto* dropEvent = static_cast<QDropEvent*>(event);
    const XmlImportDrop::Offer offer =
        XmlImportDrop::classify(dropEvent->mimeData(), xmlFileDropAllowed());
    if (offer.decision == XmlImportDrop::Decision::Unrelated) return false;

    if (offer.decision == XmlImportDrop::Decision::Reject) {
        dropEvent->ignore();
        setXmlDropHighlightVisible(false);
        if (event->type() == QEvent::Drop) xmlDragClaimed_ = false;
        else xmlDragClaimed_ = true;
        return true;
    }

    dropEvent->acceptProposedAction();
    if (event->type() == QEvent::Drop) {
        xmlDragClaimed_ = false;
        setXmlDropHighlightVisible(false);
        importXmlFromFile(offer.filePath);
        return true;
    }
    xmlDragClaimed_ = true;
    setXmlDropHighlightVisible(true);
    return true;
}

void WorkWindow::setXmlDropHighlightVisible(bool visible) {
    if (!visible) {
        if (xmlDropHighlight_) xmlDropHighlight_->hide();
        return;
    }
    if (!xmlDropHighlight_) {
        auto highlight = makeQtPtr<XmlDropHighlight>(this);
        xmlDropHighlight_ = highlight.get();
    }
    xmlDropHighlight_->setGeometry(rect());
    xmlDropHighlight_->raise();
    xmlDropHighlight_->show();
}

void WorkWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (xmlDropHighlight_) xmlDropHighlight_->setGeometry(rect());
    enforceSidePanelWidthLimits();
}

void WorkWindow::importXmlFromFile(const QString& filePath) {
    if (xmlImportActive_ || !xmlImportAvailable() || filePath.isEmpty()) return;
    const XmlImportActivityGuard activity(xmlImportActive_);

    QVector<XmlImporter::ParsedInstance> instances;
    QString parseError;
    if (!XmlImporter::parse(filePath, &instances, &parseError)) {
        QMessageBox::warning(this, AppLocale::trUi("xml_import.title"), parseError);
        return;
    }

    const std::optional<TagSession::ImportMode> importMode = promptXmlImportMode();
    if (!importMode.has_value()) return;

    const XmlImporter::SyncAnchorResult anchor = XmlImporter::syncAnchorInstance(instances);
    if (!anchor.found) {
        QMessageBox::warning(this, AppLocale::trUi("xml_import.title"),
                             AppLocale::trUi("xml_import.no_sync_anchor"));
        return;
    }

    const std::optional<qint64> offsetMs = promptXmlSyncOffset(anchor, instances);
    if (!offsetMs.has_value()) return;

    const std::optional<XmlEventMappingDialog::ImportMappingResult> importResult =
        promptXmlEventMapping(instances, *offsetMs);
    if (!importResult.has_value()) return;

    importMappedXmlTags(*importMode, *importResult);
}

std::optional<TagSession::ImportMode> WorkWindow::promptXmlImportMode() {
    if (tagSession_->tags().isEmpty()) return TagSession::ImportMode::Replace;

    QMessageBox conflictBox(this);
    conflictBox.setWindowTitle(AppLocale::trUi("xml_import.conflict_title"));
    conflictBox.setText(AppLocale::trUi("xml_import.conflict_message"));
    QPushButton* replaceButton =
        conflictBox.addButton(AppLocale::trUi("xml_import.conflict_replace"),
                              QMessageBox::AcceptRole);
    QPushButton* mergeButton =
        conflictBox.addButton(AppLocale::trUi("xml_import.conflict_merge"),
                              QMessageBox::AcceptRole);
    conflictBox.addButton(AppLocale::trUi("xml_import.cancel"), QMessageBox::RejectRole);
    conflictBox.setDefaultButton(replaceButton);
    conflictBox.exec();
    if (conflictBox.clickedButton() == replaceButton) return TagSession::ImportMode::Replace;
    if (conflictBox.clickedButton() == mergeButton) return TagSession::ImportMode::Merge;
    return std::nullopt;
}

std::optional<qint64> WorkWindow::promptXmlSyncOffset(
    const XmlImporter::SyncAnchorResult& anchor,
    const QVector<XmlImporter::ParsedInstance>& instances) {
    XmlSyncDialog syncDialog(videoPlayer_, anchor.instance, instances, anchor.usedFallback, this);
    syncDialog.setModal(true);
    if (videoPlayer_) {
        videoPlayer_->setPlaybackKeyboardShortcutsEnabled(false);
    }
    const int syncResult = syncDialog.exec();
    if (videoPlayer_) {
        videoPlayer_->setPlaybackKeyboardShortcutsEnabled(true);
    }
    if (syncResult != QDialog::Accepted) return std::nullopt;
    return syncDialog.offsetMs();
}

std::optional<XmlEventMappingDialog::ImportMappingResult> WorkWindow::promptXmlEventMapping(
    const QVector<XmlImporter::ParsedInstance>& instances,
    qint64 offsetMs) {
    XmlEventMappingDialog mappingDialog(instances, offsetMs, tagSession_, this);
    mappingDialog.setModal(true);
    if (mappingDialog.exec() != QDialog::Accepted) return std::nullopt;

    const XmlEventMappingDialog::ImportMappingResult importResult = mappingDialog.importResult();
    if (importResult.tags.isEmpty()) {
        QMessageBox::information(this, AppLocale::trUi("xml_import.title"),
                                 AppLocale::trUi("xml_import.mapping_none_selected"));
        return std::nullopt;
    }
    return importResult;
}

void WorkWindow::importMappedXmlTags(TagSession::ImportMode importMode,
                                    const XmlEventMappingDialog::ImportMappingResult& importResult) {
    const qint64 videoDurationMs = videoPlayer_->durationMs();
    const TagSession::ImportResult result =
        tagSession_->importTags(importResult.tags, importMode, videoDurationMs);

    const int dialogSkipped = importResult.skippedInstanceCount;
    QMessageBox::information(
        this,
        AppLocale::trUi("xml_import.title"),
        AppLocale::trUi("xml_import.complete_summary")
            .arg(result.importedCount)
            .arg(dialogSkipped)
            .arg(result.clampedCount));
    showXmlImportAdjustmentNotice(importResult.adjustedBeforeStartCount);
}

void WorkWindow::onModeToggled() {
    auto* modeButton = qobject_cast<QToolButton*>(sender());
    if (!modeButton) return;
    if (modeButton == modeTaggingButton_) {
        setMode(Mode::Tagging);
    } else if (modeButton == modeAnalyzingButton_) {
        setMode(Mode::Analyzing);
    } else if (modeButton == modePresentingButton_) {
        setMode(Mode::Presenting);
    }
}

void WorkWindow::onPresentationSelectionChanged(const QVector<int>& tagSessionIndexes) {
    if (!presentationQueue_) return;
    presentationQueue_->setSelectedTagIndexes(tagSessionIndexes);
}

void WorkWindow::onPresentationClipActivated(int tagSessionIndex) {
    if (!presentationQueue_) return;
    if (mode_ != Mode::Presenting) setMode(Mode::Presenting);
    if (!presentationQueue_->setCurrentTagIndex(tagSessionIndex)) return;
    presentationPlaybackController_->showPresentationClip(presentationQueue_->currentIndex());
}

void WorkWindow::onPresentationLeadLagEdited(qint64 leadMs, qint64 lagMs) {
    if (!presentationQueue_) return;
    const PresentationQueue::Clip* clip = presentationQueue_->currentClip();
    if (!clip) return;
    const qint64 markMs = clip->markMs;
    presentationQueue_->setClipInterval(presentationQueue_->currentIndex(), markMs - leadMs,
                                        markMs + lagMs);
}

void WorkWindow::onPresentationApplyLeadLagToAll(qint64 leadMs, qint64 lagMs) {
    if (!presentationQueue_) return;
    presentationQueue_->applyLeadLagToAllClips(leadMs, lagMs);
    presentationPlaybackController_->configurePresentationClipBarForCurrentClip();
}

void WorkWindow::onPresentationShowNotesToggled() {
    presentationPlaybackController_->updatePresentationStage();
}

void WorkWindow::onTagSelectionChanged() {
    notesController_->flushPendingClipNote();
    notesController_->loadClipNoteForSelectedTag();
}

void WorkWindow::showStatsOverlay() {
    if (mode_ != Mode::Tagging) return;
    if (!statsOverlayDialog_) {
        statsOverlayDialog_ = new QDialog(this, Qt::Window | Qt::WindowStaysOnTopHint);
        statsOverlayDialog_->setWindowTitle(AppLocale::trUi("stats.overlay_title"));
        statsOverlayDialog_->setAttribute(Qt::WA_DeleteOnClose, false);
        auto* layout = new QVBoxLayout(statsOverlayDialog_);
        layout->setContentsMargins(12, 12, 12, 12);
        statsOverlay_ = new StatsWindow(statsOverlayDialog_);
        statsOverlay_->setTagSession(tagSession_);
        layout->addWidget(statsOverlay_);
        connect(statsOverlay_, &StatsWindow::filterByEventPathRequested, tagsTableController_.get(),
                &TagsTableController::onFilterByEventPathRequested);
    }
    if (statsOverlay_) statsOverlay_->setTagSession(tagSession_);
    statsOverlayDialog_->raise();
    statsOverlayDialog_->show();
}

void WorkWindow::seekVideoToTagsTableRow(int row) {
    if (row < 0 || !videoPlayer_ || !tagsModel_) return;
    videoPlayer_->seekToMs(tagsModel_->markMsAt(row));
}

void WorkWindow::flashNewTagRow(quint64 tagId) {
    if (!tagsModel_ || tagId == 0) return;
    if (tagsModel_->rowForTagId(tagId) < 0) return;
    if (newTagFlashTimer_) {
        newTagFlashTimer_->stop();
    } else {
        newTagFlashTimer_ = new QTimer(this);
        newTagFlashTimer_->setSingleShot(true);
        connect(newTagFlashTimer_, &QTimer::timeout, this, &WorkWindow::fadeNewTagFlash);
    }
    tagsModel_->setFlashTagId(tagId);
    Motion::animateColor(tagsModel_, "flashTint", Style::ThemeColors::playheadHighlight(), 0);
    newTagFlashTimer_->start(500);
}

void WorkWindow::fadeNewTagFlash() {
    if (!tagsModel_ || tagsModel_->flashTint().alpha() == 0) return;
    QColor clearTint = Style::ThemeColors::playheadHighlight();
    clearTint.setAlpha(0);
    Motion::animateColor(tagsModel_, "flashTint", clearTint, Motion::kHoverIn);
}

void WorkWindow::onDeleteSelectedTag() {
    if (!tagsTable_ || !tagSession_ || !tagsModel_) return;

    const quint64 tagId = notesController_->selectedTagId();
    if (tagId == 0) return;

    const int tagIndex = notesController_->sessionIndexForTagId(tagId);
    if (tagIndex < 0 || !tagSession_->isValidTagIndex(tagIndex)) return;

    notesController_->discardPendingClipNoteForRemovedTag(tagId);
    tagSession_->removeTag(tagIndex);
}

void WorkWindow::onUndoLastTag() {
    if (!tagSession_) return;
    const int tagCount = tagSession_->tags().size();
    if (tagCount == 0) return;
    tagSession_->removeTag(tagCount - 1);
}

