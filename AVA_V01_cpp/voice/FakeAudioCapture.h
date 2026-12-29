#pragma once

#include "AudioCapture.h"

/// Test microphone. Tests push frames and onset; no hardware is opened.
class FakeAudioCapture final : public AudioCapture {
  Q_OBJECT

public:
  explicit FakeAudioCapture(QObject* parent = nullptr);

  bool isAvailable() const override;
  bool isCapturing() const override;
  void requestPermission() override;
  void startCapture() override;
  void stopCapture() override;

  void setAvailable(bool available);
  void setPermissionGranted(bool granted);
  void emitFrame(const AudioPcmFrame& frame);
  void emitSpeechOnset(qint64 audioHostTimeMs = 0);
  void emitSpeechEnded();

  int startCount() const { return startCount_; }
  int currentUtteranceId() const { return currentUtteranceId_; }

private:
  bool available_ = true;
  bool capturing_ = false;
  bool permissionGranted_ = true;
  int startCount_ = 0;
  int currentUtteranceId_ = 0;
};
