#include "FakeTranscriptionEngine.h"

FakeTranscriptionEngine::FakeTranscriptionEngine(QObject* parent) : TranscriptionEngine(parent) {}

bool FakeTranscriptionEngine::isAvailable() const { return available_ && !offlineModelMissing_; }

bool FakeTranscriptionEngine::isRunning() const { return running_; }

void FakeTranscriptionEngine::setContextualPhrases(const QStringList& phrases) {
  contextualPhrases_ = phrases;
}

void FakeTranscriptionEngine::requestPermission() {
  if (!permissionGranted_) {
    emit permissionFinished(false, SpeechEngineError::PermissionDenied);
    return;
  }
  if (offlineModelMissing_) {
    emit permissionFinished(false, SpeechEngineError::OfflineModelMissing);
    return;
  }
  emit permissionFinished(true, SpeechEngineError::None);
}

void FakeTranscriptionEngine::startTranscription() { running_ = isAvailable() && permissionGranted_; }

void FakeTranscriptionEngine::stopTranscription() {
  running_ = false;
  emit transcriptionStopped();
}

void FakeTranscriptionEngine::appendAudio(const AudioPcmFrame& frame) {
  ++appendedFrameCount_;
  lastPcm_ = frame.pcmInt16Mono;
  lastSampleRateHz_ = frame.sampleRateHz;
}

void FakeTranscriptionEngine::beginUtterance() { ++beginUtteranceCount_; }

void FakeTranscriptionEngine::finishUtterance() { ++finishUtteranceCount_; }

void FakeTranscriptionEngine::setAvailable(bool available) {
  available_ = available;
  emit availabilityChanged();
}

void FakeTranscriptionEngine::setPermissionGranted(bool granted) { permissionGranted_ = granted; }

void FakeTranscriptionEngine::setOfflineModelMissing(bool missing) {
  offlineModelMissing_ = missing;
  emit availabilityChanged();
}

void FakeTranscriptionEngine::emitPartial(const QString& text) { emit partialText(text); }

void FakeTranscriptionEngine::emitFinal(const QString& text, double confidence) {
  SpeechRecognition recognition;
  recognition.text = text;
  recognition.confidence = confidence;
  recognition.isFinal = true;
  emit recognitionFinished(recognition);
}

void FakeTranscriptionEngine::emitAbandoned() { emit utteranceAbandoned(); }

void FakeTranscriptionEngine::emitFailure(const QString& message) {
  emit transcriptionFailed(SpeechEngineError::Unavailable, message);
}
