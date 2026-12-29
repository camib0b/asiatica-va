#include "FakeSpeechCommandEngine.h"

FakeSpeechCommandEngine::FakeSpeechCommandEngine(QObject* parent) : SpeechCommandEngine(parent) {}

bool FakeSpeechCommandEngine::isAvailable() const { return available_ && !offlineModelMissing_; }

bool FakeSpeechCommandEngine::offlineModelMissing() const { return offlineModelMissing_; }

void FakeSpeechCommandEngine::refreshAvailability() { emit availabilityChanged(); }

bool FakeSpeechCommandEngine::isListening() const { return listening_; }

void FakeSpeechCommandEngine::setContextualPhrases(const QStringList& phrases) {
  contextualPhrases_ = phrases;
}

void FakeSpeechCommandEngine::setRecognitionLanguage(AppLocale::Language language) {
  language_ = language;
}

void FakeSpeechCommandEngine::requestPermissions() {
  emit permissionFinished(permissionGranted_,
                          permissionGranted_ ? QString() : permissionErrorMessage_);
}

void FakeSpeechCommandEngine::setPermissionErrorMessage(const QString& errorMessage) {
  permissionErrorMessage_ = errorMessage;
}

void FakeSpeechCommandEngine::startListening() {
  ++startCount_;
  if (!available_ || !permissionGranted_) {
    emit listeningFailed(QStringLiteral("unavailable"));
    return;
  }
  listening_ = true;
}

void FakeSpeechCommandEngine::stopListening() {
  ++stopCount_;
  listening_ = false;
  emit listeningStopped();
}

void FakeSpeechCommandEngine::setAvailable(bool available) {
  available_ = available;
  emit availabilityChanged();
}

void FakeSpeechCommandEngine::setOfflineModelMissing(bool missing) {
  offlineModelMissing_ = missing;
  emit availabilityChanged();
}

void FakeSpeechCommandEngine::setPermissionGranted(bool granted) { permissionGranted_ = granted; }

void FakeSpeechCommandEngine::emitSpeechOnset(qint64 audioHostTimeMs) {
  ++currentUtteranceId_;
  emit speechOnset(currentUtteranceId_, audioHostTimeMs);
}

void FakeSpeechCommandEngine::emitPartial(const QString& text) {
  if (currentUtteranceId_ == 0) ++currentUtteranceId_;
  emit partialText(currentUtteranceId_, text);
}

void FakeSpeechCommandEngine::emitFinal(const QString& text, double confidence) {
  if (currentUtteranceId_ == 0) ++currentUtteranceId_;
  SpeechRecognition recognition;
  recognition.text = text;
  recognition.confidence = confidence;
  recognition.isFinal = true;
  emit recognitionFinished(currentUtteranceId_, recognition);
}

void FakeSpeechCommandEngine::emitAbandoned() {
  if (currentUtteranceId_ == 0) return;
  emit utteranceAbandoned(currentUtteranceId_);
}

void FakeSpeechCommandEngine::emitFailure(const QString& message) { emit listeningFailed(message); }
