#pragma once

#include "../voice/TranscriptionEngine.h"

#include <memory>

/// On-device Apple speech recognition for Chilean Spanish only.
/// requiresOnDeviceRecognition is always set; there is no network fallback and
/// no second English recognizer.
class AppleSpeechTranscriptionEngine final : public TranscriptionEngine {
  Q_OBJECT

public:
  explicit AppleSpeechTranscriptionEngine(QObject* parent = nullptr);
  ~AppleSpeechTranscriptionEngine() override;

  bool isAvailable() const override;
  bool isRunning() const override;
  void setContextualPhrases(const QStringList& phrases) override;
  void requestPermission() override;
  void startTranscription() override;
  void stopTranscription() override;
  void appendAudio(const AudioPcmFrame& frame) override;
  void beginUtterance() override;
  void finishUtterance() override;
  void refreshAvailability() override;

private:
  class Private;
  std::unique_ptr<Private> private_;
};
