#include "FakeAudioCapture.h"

FakeAudioCapture::FakeAudioCapture(QObject* parent) : AudioCapture(parent) {}

bool FakeAudioCapture::isAvailable() const { return available_; }

bool FakeAudioCapture::isCapturing() const { return capturing_; }

void FakeAudioCapture::requestPermission() {
  emit permissionFinished(permissionGranted_, permissionGranted_ ? SpeechEngineError::None
                                                                 : SpeechEngineError::PermissionDenied);
}

void FakeAudioCapture::startCapture() {
  ++startCount_;
  capturing_ = available_ && permissionGranted_;
}

void FakeAudioCapture::stopCapture() {
  capturing_ = false;
  emit captureStopped();
}

void FakeAudioCapture::setAvailable(bool available) { available_ = available; }

void FakeAudioCapture::setPermissionGranted(bool granted) { permissionGranted_ = granted; }

void FakeAudioCapture::emitFrame(const AudioPcmFrame& frame) { emit pcmFrame(frame); }

void FakeAudioCapture::emitSpeechOnset(qint64 audioHostTimeMs) {
  ++currentUtteranceId_;
  emit speechOnset(currentUtteranceId_, audioHostTimeMs);
}

void FakeAudioCapture::emitSpeechEnded() { emit speechEnded(currentUtteranceId_); }
