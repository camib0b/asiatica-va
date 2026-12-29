#pragma once

#include "SpeechRecognition.h"

#include "../i18n/AppLocale.h"

#include <QObject>
#include <QString>
#include <QStringList>

/// Engine-agnostic speech input seen by matching and dispatch.
/// Implementations compose AudioCapture and TranscriptionEngine. Matching and
/// action dispatch subscribe to the signals and never include an engine header.
///
/// A later ElevenLabs Scribe v2 Realtime engine implements TranscriptionEngine
/// and reuses AudioCapture. Capture already emits 16 kHz mono PCM with host
/// timestamps. Onset stays on the capture clock, so swapping the recognizer
/// does not change tag timing.
class SpeechCommandEngine : public QObject {
  Q_OBJECT

public:
  explicit SpeechCommandEngine(QObject* parent = nullptr);
  ~SpeechCommandEngine() override = default;

  /// False when this build or this Mac cannot run the engine offline.
  virtual bool isAvailable() const = 0;
  /// True when the engine is installed but the offline es-CL pack is missing.
  virtual bool offlineModelMissing() const { return false; }
  /// Re-read on-device availability after the coach may have installed a pack.
  virtual void refreshAvailability() {}
  virtual bool isListening() const = 0;

  /// Phrases the recognizer should prefer. Derived from the command vocabulary.
  virtual void setContextualPhrases(const QStringList& phrases) = 0;
  virtual void setRecognitionLanguage(AppLocale::Language language) = 0;

  /// Shows the macOS microphone and speech-recognition prompts when needed.
  /// Emits permissionFinished when the answer is known.
  virtual void requestPermissions() = 0;

  virtual void startListening() = 0;
  virtual void stopListening() = 0;

  /// Opens the System Settings pane that can restore a denied permission.
  virtual void openPrivacySettings() {}

signals:
  void permissionFinished(bool granted, const QString& errorMessage);
  void availabilityChanged();
  /// Voice-activity onset for one utterance. \p audioHostTimeMs is a monotonic
  /// host clock in milliseconds. The video position at this moment is the tag mark.
  void speechOnset(int utteranceId, qint64 audioHostTimeMs);
  void partialText(int utteranceId, const QString& text);
  void recognitionFinished(int utteranceId, const SpeechRecognition& recognition);
  /// The recognizer dropped this utterance without a final transcript.
  void utteranceAbandoned(int utteranceId);
  void listeningFailed(const QString& errorMessage);
  void listeningStopped();
};
