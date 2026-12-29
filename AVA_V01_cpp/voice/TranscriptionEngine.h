#pragma once

#include "AudioPcmFrame.h"
#include "SpeechEngineError.h"
#include "SpeechRecognition.h"

#include <QObject>
#include <QStringList>

/// Consumes PCM frames and emits partial and final transcripts.
/// A later ElevenLabs Scribe engine implements this class and reuses AudioCapture.
class TranscriptionEngine : public QObject {
  Q_OBJECT

public:
  explicit TranscriptionEngine(QObject* parent = nullptr);
  ~TranscriptionEngine() override = default;

  virtual bool isAvailable() const = 0;
  virtual bool isRunning() const = 0;

  virtual void setContextualPhrases(const QStringList& phrases) = 0;
  virtual void requestPermission() = 0;
  virtual void startTranscription() = 0;
  virtual void stopTranscription() = 0;
  virtual void appendAudio(const AudioPcmFrame& frame) = 0;
  /// Capture decided speech started. Apple speech uses this to delay task rotation.
  virtual void beginUtterance() = 0;
  /// Capture decided the utterance ended. Apple speech uses this to finish the task.
  virtual void finishUtterance() = 0;
  /// Re-read on-device availability after the coach may have installed a pack.
  virtual void refreshAvailability() {}

signals:
  void permissionFinished(bool granted, SpeechEngineError error);
  void availabilityChanged();
  void partialText(const QString& text);
  void recognitionFinished(const SpeechRecognition& recognition);
  /// Current utterance ended without a usable final transcript. Listening continues.
  void utteranceAbandoned();
  void transcriptionFailed(SpeechEngineError error, const QString& detail);
  void transcriptionStopped();
};
