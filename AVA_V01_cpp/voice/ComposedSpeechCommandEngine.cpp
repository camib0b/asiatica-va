#include "ComposedSpeechCommandEngine.h"

#include <QDesktopServices>
#include <QUrl>

ComposedSpeechCommandEngine::ComposedSpeechCommandEngine(
    std::unique_ptr<AudioCapture> capture, std::unique_ptr<TranscriptionEngine> transcription,
    QObject* parent)
    : SpeechCommandEngine(parent),
      capture_(std::move(capture)),
      transcription_(std::move(transcription)) {
  if (capture_) {
    connect(capture_.get(), &AudioCapture::permissionFinished, this,
            &ComposedSpeechCommandEngine::handleCapturePermission);
    connect(capture_.get(), &AudioCapture::pcmFrame, this, &ComposedSpeechCommandEngine::handlePcmFrame);
    connect(capture_.get(), &AudioCapture::speechOnset, this,
            &ComposedSpeechCommandEngine::handleSpeechOnset);
    connect(capture_.get(), &AudioCapture::speechEnded, this,
            &ComposedSpeechCommandEngine::handleSpeechEnded);
    connect(capture_.get(), &AudioCapture::captureFailed, this,
            [this](SpeechEngineError error) { failListening(error, QString()); });
  }
  if (transcription_) {
    connect(transcription_.get(), &TranscriptionEngine::permissionFinished, this,
            &ComposedSpeechCommandEngine::handleTranscriptionPermission);
    connect(transcription_.get(), &TranscriptionEngine::availabilityChanged, this,
            &SpeechCommandEngine::availabilityChanged);
    connect(transcription_.get(), &TranscriptionEngine::partialText, this,
            &ComposedSpeechCommandEngine::handlePartialText);
    connect(transcription_.get(), &TranscriptionEngine::recognitionFinished, this,
            &ComposedSpeechCommandEngine::handleRecognitionFinished);
    connect(transcription_.get(), &TranscriptionEngine::utteranceAbandoned, this,
            &ComposedSpeechCommandEngine::handleUtteranceAbandoned);
    connect(transcription_.get(), &TranscriptionEngine::transcriptionFailed, this,
            &ComposedSpeechCommandEngine::failListening);
  }
}

ComposedSpeechCommandEngine::~ComposedSpeechCommandEngine() { stopListening(); }

bool ComposedSpeechCommandEngine::isAvailable() const {
  return capture_ && transcription_ && capture_->isAvailable() && transcription_->isAvailable();
}

bool ComposedSpeechCommandEngine::offlineModelMissing() const {
  return capture_ && capture_->isAvailable() && transcription_ && !transcription_->isAvailable();
}

void ComposedSpeechCommandEngine::refreshAvailability() {
  if (transcription_) transcription_->refreshAvailability();
  emit availabilityChanged();
}

bool ComposedSpeechCommandEngine::isListening() const { return listening_; }

void ComposedSpeechCommandEngine::setContextualPhrases(const QStringList& phrases) {
  if (transcription_) transcription_->setContextualPhrases(phrases);
}

void ComposedSpeechCommandEngine::setRecognitionLanguage(AppLocale::Language) {
  // v1 uses one es-CL recognizer. English command names stay available as aliases.
}

void ComposedSpeechCommandEngine::requestPermissions() {
  lastDeniedPermissionWasSpeech_ = false;
  if (!capture_ || !transcription_) {
    emit permissionFinished(false, QStringLiteral("unavailable"));
    return;
  }
  waitingForCapturePermission_ = true;
  waitingForTranscriptionPermission_ = false;
  capture_->requestPermission();
}

void ComposedSpeechCommandEngine::startListening() {
  if (listening_ || !capture_ || !transcription_) return;
  if (!isAvailable()) {
    emit listeningFailed(QStringLiteral("offline-model-missing"));
    return;
  }
  clearUtteranceState();
  transcription_->startTranscription();
  if (!transcription_->isRunning()) {
    emit listeningFailed(QStringLiteral("offline-model-missing"));
    return;
  }
  capture_->startCapture();
  if (!capture_->isCapturing()) {
    transcription_->stopTranscription();
    emit listeningFailed(QStringLiteral("could not start the microphone"));
    return;
  }
  listening_ = true;
}

void ComposedSpeechCommandEngine::stopListening() {
  const bool wasListening = listening_;
  listening_ = false;
  clearUtteranceState();
  if (capture_ && capture_->isCapturing()) capture_->stopCapture();
  if (transcription_ && transcription_->isRunning()) transcription_->stopTranscription();
  if (wasListening) emit listeningStopped();
}

void ComposedSpeechCommandEngine::openPrivacySettings() {
  if (offlineModelMissing()) {
    const QUrl dictationSettings(
        QStringLiteral("x-apple.systempreferences:com.apple.Keyboard-Settings.extension"));
    if (QDesktopServices::openUrl(dictationSettings)) return;
  }
  const QString pane = lastDeniedPermissionWasSpeech_ ? QStringLiteral("Privacy_SpeechRecognition")
                                                      : QStringLiteral("Privacy_Microphone");
  const QUrl legacySettings(
      QStringLiteral("x-apple.systempreferences:com.apple.preference.security?") + pane);
  if (!QDesktopServices::openUrl(legacySettings)) {
    QDesktopServices::openUrl(QUrl(
        QStringLiteral("x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension?") +
        pane));
  }
}

void ComposedSpeechCommandEngine::handleCapturePermission(bool granted, SpeechEngineError error) {
  if (!waitingForCapturePermission_) return;
  waitingForCapturePermission_ = false;
  if (!granted) {
    lastDeniedPermissionWasSpeech_ = false;
    emit permissionFinished(false, QStringLiteral("denied-microphone"));
    Q_UNUSED(error);
    return;
  }
  waitingForTranscriptionPermission_ = true;
  transcription_->requestPermission();
}

void ComposedSpeechCommandEngine::handleTranscriptionPermission(bool granted,
                                                                SpeechEngineError error) {
  if (!waitingForTranscriptionPermission_) return;
  waitingForTranscriptionPermission_ = false;
  if (!granted) {
    lastDeniedPermissionWasSpeech_ = true;
    if (error == SpeechEngineError::OfflineModelMissing) {
      emit permissionFinished(false, QStringLiteral("offline-model-missing"));
      return;
    }
    emit permissionFinished(false, QStringLiteral("denied-speech"));
    return;
  }
  if (!isAvailable()) {
    emit permissionFinished(false, QStringLiteral("offline-model-missing"));
    return;
  }
  emit permissionFinished(true, QString());
}

void ComposedSpeechCommandEngine::handlePcmFrame(const AudioPcmFrame& frame) {
  if (!listening_ || !transcription_) return;
  transcription_->appendAudio(frame);
}

void ComposedSpeechCommandEngine::handleSpeechOnset(int utteranceId, qint64 audioHostTimeMs) {
  if (!listening_) return;
  openUtteranceId_ = utteranceId;
  if (transcription_) transcription_->beginUtterance();
  emit speechOnset(utteranceId, audioHostTimeMs);
}

void ComposedSpeechCommandEngine::handleSpeechEnded(int utteranceId) {
  if (!listening_ || !transcription_) return;
  if (utteranceId != openUtteranceId_) return;
  utterancesAwaitingFinal_.enqueue(utteranceId);
  openUtteranceId_ = 0;
  transcription_->finishUtterance();
}

void ComposedSpeechCommandEngine::handlePartialText(const QString& text) {
  if (!listening_) return;
  const int utteranceId = currentPartialUtteranceId();
  if (utteranceId == 0) return;
  emit partialText(utteranceId, text);
}

void ComposedSpeechCommandEngine::handleRecognitionFinished(const SpeechRecognition& recognition) {
  if (!listening_) return;
  const int utteranceId = takeFinishedUtteranceId();
  if (utteranceId == 0) return;
  emit recognitionFinished(utteranceId, recognition);
}

void ComposedSpeechCommandEngine::handleUtteranceAbandoned() {
  if (!listening_) return;
  const int utteranceId = takeFinishedUtteranceId();
  if (utteranceId == 0) return;
  emit utteranceAbandoned(utteranceId);
}

void ComposedSpeechCommandEngine::clearUtteranceState() {
  openUtteranceId_ = 0;
  utterancesAwaitingFinal_.clear();
}

int ComposedSpeechCommandEngine::takeFinishedUtteranceId() {
  if (!utterancesAwaitingFinal_.isEmpty()) return utterancesAwaitingFinal_.dequeue();
  const int utteranceId = openUtteranceId_;
  openUtteranceId_ = 0;
  return utteranceId;
}

int ComposedSpeechCommandEngine::currentPartialUtteranceId() const {
  if (openUtteranceId_ != 0) return openUtteranceId_;
  if (!utterancesAwaitingFinal_.isEmpty()) return utterancesAwaitingFinal_.head();
  return 0;
}

void ComposedSpeechCommandEngine::failListening(SpeechEngineError error, const QString& detail) {
  stopListening();
  if (error == SpeechEngineError::OfflineModelMissing) {
    emit listeningFailed(QStringLiteral("offline-model-missing"));
    return;
  }
  emit listeningFailed(detail.isEmpty() ? failureCode(error) : detail);
}

QString ComposedSpeechCommandEngine::failureCode(SpeechEngineError error) const {
  switch (error) {
    case SpeechEngineError::PermissionDenied:
      return QStringLiteral("denied");
    case SpeechEngineError::OfflineModelMissing:
      return QStringLiteral("offline-model-missing");
    case SpeechEngineError::MicrophoneFailed:
      return QStringLiteral("could not start the microphone");
    case SpeechEngineError::Unavailable:
    case SpeechEngineError::None:
      return QStringLiteral("unavailable");
  }
  return QStringLiteral("unavailable");
}
