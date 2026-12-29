#include "VoiceCommandBar.h"

#include "../i18n/AppLocale.h"
#include "../style/StyleProps.h"
#include "SpeechCommandTypes.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSizePolicy>
#include <QToolButton>

#include <algorithm>

VoiceCommandBar::VoiceCommandBar(VoiceCommandController* controller, QWidget* parent)
    : QWidget(parent), controller_(controller) {
  setObjectName(QStringLiteral("VoiceCommandBar"));
  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(8);

  microphoneButton_ = new QToolButton(this);
  microphoneButton_->setObjectName(QStringLiteral("VoiceMicrophoneButton"));
  microphoneButton_->setCheckable(true);
  microphoneButton_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
  Style::setVariant(microphoneButton_, "ghost");
  Style::setSize(microphoneButton_, "sm");
  Style::usePointingHandCursor(microphoneButton_);
  microphoneButton_->setFocusPolicy(Qt::NoFocus);
  microphoneButton_->installEventFilter(this);

  settingsButton_ = new QToolButton(this);
  settingsButton_->setObjectName(QStringLiteral("VoiceSettingsButton"));
  settingsButton_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
  Style::setVariant(settingsButton_, "ghost");
  Style::setSize(settingsButton_, "sm");
  Style::usePointingHandCursor(settingsButton_);
  settingsButton_->setFocusPolicy(Qt::NoFocus);
  settingsButton_->hide();

  listeningIndicator_ = new QWidget(this);
  listeningIndicator_->setObjectName(QStringLiteral("VoiceListeningIndicator"));
  listeningIndicator_->setFixedSize(10, 10);

  statusLabel_ = new QLabel(this);
  statusLabel_->setObjectName(QStringLiteral("VoiceStatusLabel"));
  statusLabel_->setTextFormat(Qt::PlainText);
  statusLabel_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);

  feedbackLabel_ = new QLabel(this);
  feedbackLabel_->setObjectName(QStringLiteral("VoiceFeedbackLabel"));
  feedbackLabel_->setTextFormat(Qt::PlainText);
  feedbackLabel_->setWordWrap(false);
  feedbackLabel_->setMinimumWidth(0);
  feedbackLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  feedbackLabel_->setMaximumWidth(360);

  layout->addWidget(microphoneButton_, 0, Qt::AlignVCenter);
  layout->addWidget(settingsButton_, 0, Qt::AlignVCenter);
  layout->addWidget(listeningIndicator_, 0, Qt::AlignVCenter);
  layout->addWidget(statusLabel_, 0, Qt::AlignVCenter);
  layout->addWidget(feedbackLabel_, 1, Qt::AlignVCenter);

  if (controller_) {
    connect(microphoneButton_, &QToolButton::clicked, this, [this]() {
      if (ignoreNextMicrophoneClick_) {
        ignoreNextMicrophoneClick_ = false;
        return;
      }
      if (controller_) controller_->toggleListening();
    });
    connect(settingsButton_, &QToolButton::clicked, controller_,
            &VoiceCommandController::openPrivacySettings);
    connect(controller_, &VoiceCommandController::stateChanged, this,
            &VoiceCommandBar::refreshFromController);
    connect(controller_, &VoiceCommandController::feedbackChanged, this,
            &VoiceCommandBar::refreshFromController);
  }

  applyUiStrings();
  refreshFromController();
}

bool VoiceCommandBar::eventFilter(QObject* watched, QEvent* event) {
  if (watched == microphoneButton_ && controller_ && event && microphoneButton_->isEnabled()) {
    if (event->type() == QEvent::MouseButtonPress) {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() == Qt::LeftButton) {
        microphonePressTimer_.start();
        microphonePressStartedListening_ =
            controller_->state() == VoiceCommandController::State::Idle ||
            controller_->state() == VoiceCommandController::State::Failed ||
            controller_->state() == VoiceCommandController::State::PermissionDenied;
        if (microphonePressStartedListening_) {
          controller_->beginPushToTalk();
          ignoreNextMicrophoneClick_ = true;
        }
      }
    } else if (event->type() == QEvent::MouseButtonRelease) {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() == Qt::LeftButton && microphonePressStartedListening_ &&
          microphonePressTimer_.isValid() && microphonePressTimer_.elapsed() >= 400) {
        controller_->endPushToTalk();
      }
      microphonePressStartedListening_ = false;
      if (mouse->button() == Qt::LeftButton &&
          !microphoneButton_->rect().contains(mouse->position().toPoint())) {
        ignoreNextMicrophoneClick_ = false;
      }
    }
  }
  return QWidget::eventFilter(watched, event);
}

void VoiceCommandBar::applyUiStrings() {
  if (microphoneButton_) {
    microphoneButton_->setText(AppLocale::trUi("voice.mic"));
    microphoneButton_->setToolTip(AppLocale::trUi("voice.mic_tooltip"));
    microphoneButton_->setAccessibleName(AppLocale::trUi("voice.mic"));
  }
  if (settingsButton_) {
    settingsButton_->setText(AppLocale::trUi("voice.open_settings"));
    settingsButton_->setToolTip(AppLocale::trUi("voice.open_settings_tooltip"));
    settingsButton_->setAccessibleName(AppLocale::trUi("voice.open_settings"));
  }
  refreshFromController();
}

void VoiceCommandBar::setVideoOpen(bool videoIsOpen) {
  if (controller_) controller_->setVideoOpen(videoIsOpen);
  refreshFromController();
}

void VoiceCommandBar::refreshFromController() {
  applyVisualState();
  if (!controller_) return;
  if (feedbackLabel_) {
    const QString fullText = controller_->feedbackText();
    feedbackLabel_->setToolTip(fullText);
    const int width = std::max(feedbackLabel_->contentsRect().width(), 160);
    feedbackLabel_->setText(feedbackLabel_->fontMetrics().elidedText(fullText, Qt::ElideRight, width));
  }
}

void VoiceCommandBar::applyVisualState() {
  const VoiceCommandController::State state =
      controller_ ? controller_->state() : VoiceCommandController::State::Unavailable;
  const bool videoOpen = controller_ && controller_->videoIsOpen();
  const bool offlineMissing = controller_ && controller_->offlineModelMissing();
  const bool available = state != VoiceCommandController::State::Unavailable || offlineMissing;
  const bool listening = state == VoiceCommandController::State::Listening ||
                         state == VoiceCommandController::State::Hearing;
  const bool denied = state == VoiceCommandController::State::PermissionDenied;
  const bool showSettings = denied || (offlineMissing && videoOpen);

  if (microphoneButton_) {
    microphoneButton_->ensurePolished();
    microphoneButton_->setMinimumWidth(microphoneButton_->sizeHint().width());
    microphoneButton_->setEnabled(available && videoOpen);
    microphoneButton_->setChecked(listening);
    Style::setState(microphoneButton_, "listening", listening);
    Style::setState(microphoneButton_, "permissionDenied", denied);
    if (microphoneButton_->isEnabled()) {
      Style::usePointingHandCursor(microphoneButton_);
    } else {
      microphoneButton_->unsetCursor();
    }
  }
  if (settingsButton_) {
    settingsButton_->ensurePolished();
    settingsButton_->setMinimumWidth(settingsButton_->sizeHint().width());
    settingsButton_->setVisible(showSettings);
    settingsButton_->setEnabled(showSettings);
    if (showSettings) {
      Style::usePointingHandCursor(settingsButton_);
    } else {
      settingsButton_->unsetCursor();
    }
  }
  if (listeningIndicator_) {
    listeningIndicator_->setVisible(available);
    Style::setState(listeningIndicator_, "listening", listening);
    Style::setState(listeningIndicator_, "hearing",
                    state == VoiceCommandController::State::Hearing);
  }
  if (statusLabel_) {
    QString status;
    switch (state) {
      case VoiceCommandController::State::Listening:
        status = AppLocale::trUi("voice.status_listening");
        break;
      case VoiceCommandController::State::Hearing:
        status = AppLocale::trUi("voice.status_hearing");
        break;
      case VoiceCommandController::State::PermissionDenied:
        status = AppLocale::trUi("voice.status_denied");
        break;
      case VoiceCommandController::State::Failed:
      case VoiceCommandController::State::Unavailable:
        status = AppLocale::trUi("voice.status_unavailable");
        break;
      case VoiceCommandController::State::AwaitingPermission:
        status = AppLocale::trUi("voice.status_permission");
        break;
      case VoiceCommandController::State::Idle:
        status = videoOpen ? AppLocale::trUi("voice.status_idle") : QString();
        break;
    }
    statusLabel_->setText(status);
    Style::setState(statusLabel_, "listening", listening);
    Style::setState(statusLabel_, "denied", denied);
  }
  if (feedbackLabel_) {
    const VoiceFeedbackKind kind =
        controller_ ? controller_->feedbackKind() : VoiceFeedbackKind::None;
    Style::setState(feedbackLabel_, "heard", kind == VoiceFeedbackKind::Acted);
    Style::setState(feedbackLabel_, "notUnderstood",
                    kind == VoiceFeedbackKind::NotUnderstood ||
                        kind == VoiceFeedbackKind::CouldNotAct);
  }
}
