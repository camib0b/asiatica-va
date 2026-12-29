#pragma once

#include "SpeechCommandEngine.h"

/// Non-macOS stub. The voice button stays disabled and the rest of AVA builds.
class UnavailableSpeechCommandEngine final : public SpeechCommandEngine {
  Q_OBJECT

public:
  explicit UnavailableSpeechCommandEngine(QObject* parent = nullptr);

  bool isAvailable() const override;
  bool isListening() const override;
  void setContextualPhrases(const QStringList& phrases) override;
  void setRecognitionLanguage(AppLocale::Language language) override;
  void requestPermissions() override;
  void startListening() override;
  void stopListening() override;
};
