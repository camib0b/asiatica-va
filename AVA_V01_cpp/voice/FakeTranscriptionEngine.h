#pragma once

#include "TranscriptionEngine.h"

/// Test recognizer. Records the PCM frames it was given and lets tests emit text.
class FakeTranscriptionEngine final : public TranscriptionEngine {
  Q_OBJECT

public:
  explicit FakeTranscriptionEngine(QObject* parent = nullptr);

  bool isAvailable() const override;
  bool isRunning() const override;
  void setContextualPhrases(const QStringList& phrases) override;
  void requestPermission() override;
  void startTranscription() override;
  void stopTranscription() override;
  void appendAudio(const AudioPcmFrame& frame) override;
  void beginUtterance() override;
  void finishUtterance() override;

  void setAvailable(bool available);
  void setPermissionGranted(bool granted);
  void setOfflineModelMissing(bool missing);
  void emitPartial(const QString& text);
  void emitFinal(const QString& text, double confidence = 0.9);
  void emitAbandoned();
  void emitFailure(const QString& message);

  int appendedFrameCount() const { return appendedFrameCount_; }
  int finishUtteranceCount() const { return finishUtteranceCount_; }
  int beginUtteranceCount() const { return beginUtteranceCount_; }
  QByteArray lastPcm() const { return lastPcm_; }
  int lastSampleRateHz() const { return lastSampleRateHz_; }

private:
  bool available_ = true;
  bool running_ = false;
  bool permissionGranted_ = true;
  bool offlineModelMissing_ = false;
  int appendedFrameCount_ = 0;
  int finishUtteranceCount_ = 0;
  int beginUtteranceCount_ = 0;
  QByteArray lastPcm_;
  int lastSampleRateHz_ = 0;
  QStringList contextualPhrases_;
};
