#include "VoiceCommandController.h"

#include "SpeechCommandDispatcher.h"
#include "SpeechCommandMatcher.h"
#include "SpeechCommandVocabulary.h"

#include "../i18n/AppLocale.h"

namespace {

constexpr int kOnsetSampleIntervalMs = 40;

QString notUnderstoodFeedback(const QString& heard) {
  if (heard.trimmed().isEmpty()) return AppLocale::trUi("voice.not_understood_empty");
  return AppLocale::trUi("voice.not_understood").arg(heard.trimmed());
}

}  // namespace

VoiceCommandController::VoiceCommandController(SpeechCommandEngine* engine, VoiceCommandTarget* target,
                                               QObject* parent)
    : QObject(parent), engine_(engine), target_(target), onsetSampleTimer_(this) {
  onsetSampleTimer_.setInterval(kOnsetSampleIntervalMs);
  connect(&onsetSampleTimer_, &QTimer::timeout, this, &VoiceCommandController::recordOnsetSample);

  if (engine_ && !engine_->isAvailable()) {
    state_ = State::Unavailable;
  }
  if (!engine_) return;

  connect(engine_, &SpeechCommandEngine::permissionFinished, this,
          &VoiceCommandController::handlePermissionFinished);
  connect(engine_, &SpeechCommandEngine::speechOnset, this, &VoiceCommandController::handleSpeechOnset);
  connect(engine_, &SpeechCommandEngine::partialText, this, &VoiceCommandController::handlePartialText);
  connect(engine_, &SpeechCommandEngine::recognitionFinished, this,
          &VoiceCommandController::handleRecognitionFinished);
  connect(engine_, &SpeechCommandEngine::utteranceAbandoned, this,
          &VoiceCommandController::handleUtteranceAbandoned);
  connect(engine_, &SpeechCommandEngine::listeningFailed, this,
          &VoiceCommandController::handleListeningFailed);
  connect(engine_, &SpeechCommandEngine::listeningStopped, this,
          &VoiceCommandController::handleListeningStopped);
  connect(engine_, &SpeechCommandEngine::availabilityChanged, this, [this]() {
    if (!engine_) return;
    if (!engine_->isAvailable() && state_ != State::Unavailable) {
      stopEngine();
      state_ = State::Unavailable;
      if (videoIsOpen_) showUnavailableFeedback();
      emit stateChanged();
    } else if (engine_->isAvailable() && state_ == State::Unavailable) {
      state_ = State::Idle;
      if (videoIsOpen_) setFeedback(QString(), VoiceFeedbackKind::None);
      emit stateChanged();
    }
  });
}

bool VoiceCommandController::isAllowedTransition(State from, State to) {
  if (from == to) return true;
  switch (from) {
    case State::Unavailable:
      return to == State::Idle;
    case State::Idle:
      return to == State::AwaitingPermission || to == State::Listening || to == State::Failed ||
             to == State::Unavailable;
    case State::AwaitingPermission:
      return to == State::Listening || to == State::PermissionDenied || to == State::Idle ||
             to == State::Failed;
    case State::Listening:
      return to == State::Hearing || to == State::Idle || to == State::Failed;
    case State::Hearing:
      return to == State::Listening || to == State::Idle || to == State::Failed;
    case State::PermissionDenied:
      return to == State::AwaitingPermission || to == State::Idle;
    case State::Failed:
      return to == State::Idle || to == State::AwaitingPermission || to == State::Listening;
  }
  return false;
}

void VoiceCommandController::transitionTo(State next) {
  if (state_ == next) return;
  if (!isAllowedTransition(state_, next)) {
    Q_ASSERT_X(false, "VoiceCommandController", "illegal listening-state transition");
    return;
  }
  state_ = next;
  emit stateChanged();
}

void VoiceCommandController::setVideoOpen(bool videoIsOpen) {
  videoIsOpen_ = videoIsOpen;
  if (!videoIsOpen_) {
    stopEngine();
    if (state_ != State::Unavailable && state_ != State::PermissionDenied) {
      transitionTo(State::Idle);
    }
    setFeedback(QString(), VoiceFeedbackKind::None);
  } else if (state_ == State::Unavailable) {
    showUnavailableFeedback();
  }
  emit stateChanged();
}

void VoiceCommandController::toggleListening() {
  if (!videoIsOpen_ || !engine_) return;
  if (state_ == State::Unavailable) {
    recheckAvailability();
    if (state_ == State::Unavailable) {
      showUnavailableFeedback();
      return;
    }
  }
  if (state_ == State::Listening || state_ == State::Hearing || state_ == State::AwaitingPermission) {
    stopEngine();
    transitionTo(State::Idle);
    setFeedback(AppLocale::trUi("voice.idle"), VoiceFeedbackKind::Idle);
    return;
  }

  refreshVocabulary();
  engine_->setRecognitionLanguage(AppLocale::currentLanguage());
  transitionTo(State::AwaitingPermission);
  setFeedback(AppLocale::trUi("voice.requesting_permission"), VoiceFeedbackKind::Listening);
  engine_->requestPermissions();
}

void VoiceCommandController::beginPushToTalk() {
  if (state_ == State::Listening || state_ == State::Hearing || state_ == State::AwaitingPermission) {
    return;
  }
  pushToTalkActive_ = true;
  toggleListening();
  if (state_ != State::AwaitingPermission && state_ != State::Listening &&
      state_ != State::Hearing) {
    pushToTalkActive_ = false;
  }
}

void VoiceCommandController::endPushToTalk() {
  if (!pushToTalkActive_) return;
  pushToTalkActive_ = false;
  if (state_ == State::Listening || state_ == State::Hearing || state_ == State::AwaitingPermission) {
    stopEngine();
    if (state_ != State::Unavailable && state_ != State::PermissionDenied) {
      transitionTo(State::Idle);
    }
    setFeedback(AppLocale::trUi("voice.idle"), VoiceFeedbackKind::Idle);
  }
}

void VoiceCommandController::refreshVocabulary() {
  if (!engine_) return;
  const SpeechCommandVocabularySnapshot snapshot = currentVocabulary();
  engine_->setContextualPhrases(snapshot.contextualRecognizerPhrases);
}

void VoiceCommandController::applyUiLanguage() {
  if (engine_) {
    engine_->setRecognitionLanguage(AppLocale::currentLanguage());
    if (!engine_->isAvailable() && state_ != State::Unavailable) {
      stopEngine();
      transitionTo(State::Unavailable);
    } else if (engine_->isAvailable() && state_ == State::Unavailable) {
      transitionTo(State::Idle);
    }
  }
  refreshVocabulary();
  emit feedbackChanged();
  emit stateChanged();
}

void VoiceCommandController::openPrivacySettings() {
  if (engine_) engine_->openPrivacySettings();
}

bool VoiceCommandController::offlineModelMissing() const {
  return engine_ && engine_->offlineModelMissing();
}

void VoiceCommandController::recheckAvailability() {
  if (!engine_) return;
  engine_->refreshAvailability();
  if (engine_->isAvailable()) {
    if (state_ == State::Unavailable) {
      transitionTo(State::Idle);
      if (videoIsOpen_) setFeedback(QString(), VoiceFeedbackKind::None);
    } else if (state_ == State::Failed && videoIsOpen_) {
      transitionTo(State::Idle);
      setFeedback(AppLocale::trUi("voice.idle"), VoiceFeedbackKind::Idle);
    }
    return;
  }
  if (videoIsOpen_ && (state_ == State::Unavailable || state_ == State::Failed ||
                       state_ == State::Idle)) {
    if (state_ != State::Unavailable && state_ != State::Failed) {
      stopEngine();
      transitionTo(State::Unavailable);
    }
    showUnavailableFeedback();
  }
}

void VoiceCommandController::showUnavailableFeedback() {
  setFeedback(offlineModelMissing() ? AppLocale::trUi("voice.offline_model_missing")
                                    : AppLocale::trUi("voice.unavailable"),
              VoiceFeedbackKind::Unavailable);
}

void VoiceCommandController::handlePermissionFinished(bool granted, const QString& errorMessage) {
  if (state_ != State::AwaitingPermission) return;
  if (!granted) {
    if (errorMessage == QLatin1String("unavailable") ||
        errorMessage == QLatin1String("offline-model-missing")) {
      transitionTo(State::Failed);
      setFeedback(errorMessage == QLatin1String("offline-model-missing")
                      ? AppLocale::trUi("voice.offline_model_missing")
                      : AppLocale::trUi("voice.unavailable"),
                  VoiceFeedbackKind::Unavailable);
      return;
    }
    transitionTo(State::PermissionDenied);
    if (errorMessage == QLatin1String("denied-microphone")) {
      setFeedback(AppLocale::trUi("voice.permission_denied_microphone"),
                  VoiceFeedbackKind::PermissionDenied);
    } else if (errorMessage == QLatin1String("denied-speech")) {
      setFeedback(AppLocale::trUi("voice.permission_denied_speech"),
                  VoiceFeedbackKind::PermissionDenied);
    } else {
      setFeedback(AppLocale::trUi("voice.permission_denied"), VoiceFeedbackKind::PermissionDenied);
    }
    return;
  }
  startEngineIfReady();
}

void VoiceCommandController::startEngineIfReady() {
  if (!engine_ || !videoIsOpen_) {
    transitionTo(State::Idle);
    return;
  }
  refreshVocabulary();
  onsetClock_.clear();
  onsetMarkByUtterance_.clear();
  activeUtteranceId_.reset();
  recordOnsetSample();
  engine_->startListening();
  if (!engine_->isListening()) {
    transitionTo(State::Failed);
    showUnavailableFeedback();
    return;
  }
  onsetSampleTimer_.start();
  transitionTo(State::Listening);
  setFeedback(AppLocale::trUi("voice.listening"), VoiceFeedbackKind::Listening);
}

void VoiceCommandController::stopEngine() {
  onsetSampleTimer_.stop();
  onsetClock_.clear();
  onsetMarkByUtterance_.clear();
  activeUtteranceId_.reset();
  pushToTalkActive_ = false;
  if (target_) target_->clearPendingVoiceMarkMs();
  if (engine_ && engine_->isListening()) engine_->stopListening();
}

void VoiceCommandController::recordOnsetSample() {
  if (!target_) return;
  onsetClock_.recordSample(target_->currentHostTimeMs(), target_->currentTaggingPositionMs(),
                           target_->playbackIsPlaying());
}

void VoiceCommandController::handleSpeechOnset(int utteranceId, qint64 audioHostTimeMs) {
  if (state_ != State::Listening && state_ != State::Hearing) return;
  recordOnsetSample();
  const qint64 fallback = target_ ? target_->currentTaggingPositionMs() : 0;
  onsetMarkByUtterance_.insert(utteranceId, onsetClock_.videoPositionAt(audioHostTimeMs, fallback));
  activeUtteranceId_ = utteranceId;
  heardText_.clear();
  transitionTo(State::Hearing);
  setFeedback(AppLocale::trUi("voice.hearing"), VoiceFeedbackKind::Hearing);
}

void VoiceCommandController::handlePartialText(int utteranceId, const QString& text) {
  if (state_ != State::Listening && state_ != State::Hearing) return;
  heardText_ = text.trimmed();
  if (heardText_.isEmpty()) return;
  activeUtteranceId_ = utteranceId;
  if (state_ == State::Listening) transitionTo(State::Hearing);
  setFeedback(AppLocale::trUi("voice.heard_partial").arg(heardText_), VoiceFeedbackKind::Hearing);
}

qint64 VoiceCommandController::markForUtterance(int utteranceId) const {
  const auto iterator = onsetMarkByUtterance_.constFind(utteranceId);
  if (iterator == onsetMarkByUtterance_.cend()) return 0;
  return iterator.value();
}

void VoiceCommandController::handleRecognitionFinished(int utteranceId,
                                                       const SpeechRecognition& recognition) {
  if (state_ != State::Listening && state_ != State::Hearing) return;
  if (!recognition.isFinal) return;

  heardText_ = recognition.text.trimmed();
  const SpeechCommandMatch match = SpeechCommandMatcher::match(recognition, currentVocabulary());
  lastMatchStatus_ = match.status;
  bool performed = false;
  const bool hasMark = onsetMarkByUtterance_.contains(utteranceId);
  if (match.status == SpeechMatchStatus::Matched) {
    const SpeechDispatchResult dispatched =
        SpeechCommandDispatcher::dispatch(match, target_, markForUtterance(utteranceId), hasMark);
    performed = dispatched.performed;
  } else if (target_) {
    target_->clearPendingVoiceMarkMs();
  }

  onsetMarkByUtterance_.remove(utteranceId);
  if (activeUtteranceId_ == utteranceId) activeUtteranceId_.reset();
  setFeedback(feedbackForMatch(match, performed),
              match.status == SpeechMatchStatus::Matched && performed ? VoiceFeedbackKind::Acted
              : match.status == SpeechMatchStatus::Matched           ? VoiceFeedbackKind::CouldNotAct
                                                                     : VoiceFeedbackKind::NotUnderstood);
  if (engine_ && engine_->isListening()) {
    transitionTo(State::Listening);
  }
}

void VoiceCommandController::handleUtteranceAbandoned(int utteranceId) {
  if (state_ != State::Listening && state_ != State::Hearing) return;
  onsetMarkByUtterance_.remove(utteranceId);
  if (activeUtteranceId_ == utteranceId) activeUtteranceId_.reset();
  if (target_) target_->clearPendingVoiceMarkMs();
  if (state_ == State::Hearing && !activeUtteranceId_.has_value()) {
    transitionTo(State::Listening);
    setFeedback(AppLocale::trUi("voice.listening"), VoiceFeedbackKind::Listening);
  }
}

void VoiceCommandController::handleListeningFailed(const QString& errorMessage) {
  onsetSampleTimer_.stop();
  onsetMarkByUtterance_.clear();
  activeUtteranceId_.reset();
  if (target_) target_->clearPendingVoiceMarkMs();
  if (engine_ && engine_->isListening()) engine_->stopListening();
  if (state_ == State::Unavailable) return;
  transitionTo(State::Failed);
  setFeedback(errorMessage == QLatin1String("offline-model-missing")
                  ? AppLocale::trUi("voice.offline_model_missing")
                  : AppLocale::trUi("voice.unavailable"),
              VoiceFeedbackKind::Unavailable);
}

void VoiceCommandController::handleListeningStopped() {
  onsetSampleTimer_.stop();
  if (state_ == State::Listening || state_ == State::Hearing) {
    transitionTo(State::Idle);
  }
}

void VoiceCommandController::setFeedback(const QString& text, VoiceFeedbackKind kind) {
  if (feedbackText_ == text && feedbackKind_ == kind) return;
  feedbackText_ = text;
  feedbackKind_ = kind;
  emit feedbackChanged();
}

SpeechCommandVocabularySnapshot VoiceCommandController::currentVocabulary() const {
  const EventLabelOverrides::Table overrides =
      target_ ? target_->labelOverrides() : EventLabelOverrides::Table{};
  return SpeechCommandVocabulary::buildSnapshot(overrides);
}

QString VoiceCommandController::feedbackForMatch(const SpeechCommandMatch& match,
                                                 bool performed) const {
  if (match.status == SpeechMatchStatus::Matched && performed) {
    return AppLocale::trUi("voice.acted").arg(match.heardText, match.actionLabel);
  }
  if (match.status == SpeechMatchStatus::Matched && !performed) {
    return AppLocale::trUi("voice.could_not_act").arg(match.actionLabel);
  }
  return notUnderstoodFeedback(match.heardText);
}
