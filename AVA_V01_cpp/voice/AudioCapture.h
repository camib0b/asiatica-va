#pragma once

#include "AudioPcmFrame.h"
#include "SpeechEngineError.h"

#include <QObject>

/// Owns the microphone. Emits converted PCM frames with host timestamps and
/// voice-activity onset. Transcription engines consume these frames and never
/// open the microphone themselves.
class AudioCapture : public QObject {
  Q_OBJECT

public:
  explicit AudioCapture(QObject* parent = nullptr);
  ~AudioCapture() override = default;

  virtual bool isAvailable() const = 0;
  virtual bool isCapturing() const = 0;

  /// Shows the microphone permission prompt when needed.
  virtual void requestPermission() = 0;
  virtual void startCapture() = 0;
  virtual void stopCapture() = 0;

signals:
  void permissionFinished(bool granted, SpeechEngineError error);
  void pcmFrame(const AudioPcmFrame& frame);
  /// Voice-activity onset. \p audioHostTimeMs is the same monotonic clock as the frames.
  void speechOnset(int utteranceId, qint64 audioHostTimeMs);
  void speechEnded(int utteranceId);
  void captureFailed(SpeechEngineError error);
  void captureStopped();
};
