#pragma once

#include "../voice/SpeechCommandEngine.h"

#include <memory>

/// On-device Apple speech recognition. Audio stays on the Mac.
/// requiresOnDeviceRecognition is always set; there is no network fallback.
class AppleSpeechCommandEngine final : public SpeechCommandEngine {
  Q_OBJECT

public:
  explicit AppleSpeechCommandEngine(QObject* parent = nullptr);
  ~AppleSpeechCommandEngine() override;

  bool isAvailable() const override;
  bool isListening() const override;
  void setContextualPhrases(const QStringList& phrases) override;
  void setRecognitionLanguage(AppLocale::Language language) override;
  void requestPermissions() override;
  void startListening() override;
  void stopListening() override;
  void openPrivacySettings() override;

private:
  class Private;
  std::unique_ptr<Private> private_;
};
