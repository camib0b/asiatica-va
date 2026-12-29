#pragma once

#include "SpeechRecognition.h"

#include "../i18n/AppLocale.h"

#include <QObject>
#include <QString>
#include <QStringList>

/// Engine-agnostic speech input. Implementations own the microphone and the
/// recognizer. Matching and action dispatch subscribe to the signals and never
/// include an engine header.
///
/// A later ElevenLabs Scribe v2 Realtime engine implements this same class:
/// emit speechOnset with a monotonic host time when voice activity starts, then
/// recognitionFinished with the transcript and the same utterance id. No parser
/// or dispatcher change is required. An engine that already has PCM can keep
/// capture inside the implementation; the interface only requires text, timing,
/// and typed failures.
class SpeechCommandEngine : public QObject {
  Q_OBJECT

public:
  explicit SpeechCommandEngine(QObject* parent = nullptr);
  ~SpeechCommandEngine() override = default;

  /// False when this build or this Mac cannot run the engine offline.
  virtual bool isAvailable() const = 0;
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
  void listeningFailed(const QString& errorMessage);
  void listeningStopped();
};
