#pragma once

#include "AudioCapture.h"
#include "SpeechCommandEngine.h"
#include "TranscriptionEngine.h"

#include <QQueue>

#include <memory>

/// SpeechCommandEngine facade over one AudioCapture and one TranscriptionEngine.
/// Matching and dispatch still see only SpeechCommandEngine. Onset comes from
/// capture, so a later transcription engine does not own the tag clock.
class ComposedSpeechCommandEngine final : public SpeechCommandEngine {
  Q_OBJECT

public:
  ComposedSpeechCommandEngine(std::unique_ptr<AudioCapture> capture,
                              std::unique_ptr<TranscriptionEngine> transcription,
                              QObject* parent = nullptr);
  ~ComposedSpeechCommandEngine() override;

  bool isAvailable() const override;
  bool offlineModelMissing() const override;
  void refreshAvailability() override;
  bool isListening() const override;
  void setContextualPhrases(const QStringList& phrases) override;
  void setRecognitionLanguage(AppLocale::Language language) override;
  void requestPermissions() override;
  void startListening() override;
  void stopListening() override;
  void openPrivacySettings() override;

private:
  void handleCapturePermission(bool granted, SpeechEngineError error);
  void handleTranscriptionPermission(bool granted, SpeechEngineError error);
  void handlePcmFrame(const AudioPcmFrame& frame);
  void handleSpeechOnset(int utteranceId, qint64 audioHostTimeMs);
  void handleSpeechEnded(int utteranceId);
  void handlePartialText(const QString& text);
  void handleRecognitionFinished(const SpeechRecognition& recognition);
  void handleUtteranceAbandoned();
  void clearUtteranceState();
  int takeFinishedUtteranceId();
  int currentPartialUtteranceId() const;
  void failListening(SpeechEngineError error, const QString& detail);
  QString failureCode(SpeechEngineError error) const;

  std::unique_ptr<AudioCapture> capture_;
  std::unique_ptr<TranscriptionEngine> transcription_;
  bool listening_ = false;
  bool waitingForCapturePermission_ = false;
  bool waitingForTranscriptionPermission_ = false;
  int openUtteranceId_ = 0;
  QQueue<int> utterancesAwaitingFinal_;
  bool lastDeniedPermissionWasSpeech_ = false;
};
