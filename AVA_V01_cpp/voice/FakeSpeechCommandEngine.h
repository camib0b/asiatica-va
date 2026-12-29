#pragma once

#include "SpeechCommandEngine.h"

/// Test engine. Tests push onset and transcripts; no microphone is used.
class FakeSpeechCommandEngine final : public SpeechCommandEngine {
  Q_OBJECT

public:
  explicit FakeSpeechCommandEngine(QObject* parent = nullptr);

  bool isAvailable() const override;
  bool offlineModelMissing() const override;
  void refreshAvailability() override;
  bool isListening() const override;
  void setContextualPhrases(const QStringList& phrases) override;
  void setRecognitionLanguage(AppLocale::Language language) override;
  void requestPermissions() override;
  void startListening() override;
  void stopListening() override;

  void setAvailable(bool available);
  void setOfflineModelMissing(bool missing);
  void setPermissionGranted(bool granted);
  void setPermissionErrorMessage(const QString& errorMessage);
  void emitSpeechOnset(qint64 audioHostTimeMs = 0);
  void emitPartial(const QString& text);
  void emitFinal(const QString& text, double confidence = 0.9);
  void emitAbandoned();
  void emitFailure(const QString& message);

  QStringList contextualPhrases() const { return contextualPhrases_; }
  AppLocale::Language recognitionLanguage() const { return language_; }
  int startCount() const { return startCount_; }
  int stopCount() const { return stopCount_; }
  int currentUtteranceId() const { return currentUtteranceId_; }

private:
  bool available_ = true;
  bool offlineModelMissing_ = false;
  bool listening_ = false;
  bool permissionGranted_ = true;
  QString permissionErrorMessage_ = QStringLiteral("denied");
  QStringList contextualPhrases_;
  AppLocale::Language language_ = AppLocale::Language::Spanish;
  int startCount_ = 0;
  int stopCount_ = 0;
  int currentUtteranceId_ = 0;
};
