#pragma once

#include "SpeechCommandEngine.h"
#include "SpeechCommandTypes.h"
#include "VoiceCommandTarget.h"
#include "VoiceOnsetClock.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <optional>

/// Owns listening state and turns engine output into matched actions.
/// The engine, matcher, and target stay separate so a later engine can replace
/// Apple speech without touching this flow.
class VoiceCommandController final : public QObject {
  Q_OBJECT

public:
  enum class State {
    Unavailable = 0,
    Idle,
    AwaitingPermission,
    Listening,
    Hearing,
    PermissionDenied,
    Failed,
  };

  VoiceCommandController(SpeechCommandEngine* engine, VoiceCommandTarget* target,
                         QObject* parent = nullptr);

  State state() const { return state_; }
  bool videoIsOpen() const { return videoIsOpen_; }
  QString feedbackText() const { return feedbackText_; }
  QString heardText() const { return heardText_; }
  SpeechMatchStatus lastMatchStatus() const { return lastMatchStatus_; }
  VoiceFeedbackKind feedbackKind() const { return feedbackKind_; }

  void setVideoOpen(bool videoIsOpen);
  void toggleListening();
  void beginPushToTalk();
  void endPushToTalk();
  void refreshVocabulary();
  void applyUiLanguage();
  void openPrivacySettings();
  void recheckAvailability();
  bool offlineModelMissing() const;

  static bool isAllowedTransition(State from, State to);

signals:
  void stateChanged();
  void feedbackChanged();

private:
  void transitionTo(State next);
  void handlePermissionFinished(bool granted, const QString& errorMessage);
  void handleSpeechOnset(int utteranceId, qint64 audioHostTimeMs);
  void handlePartialText(int utteranceId, const QString& text);
  void handleRecognitionFinished(int utteranceId, const SpeechRecognition& recognition);
  void handleUtteranceAbandoned(int utteranceId);
  void handleListeningFailed(const QString& errorMessage);
  void showUnavailableFeedback();
  void handleListeningStopped();
  void startEngineIfReady();
  void stopEngine();
  void setFeedback(const QString& text, VoiceFeedbackKind kind);
  void recordOnsetSample();
  SpeechCommandVocabularySnapshot currentVocabulary() const;
  QString feedbackForMatch(const SpeechCommandMatch& match, bool performed) const;
  qint64 markForUtterance(int utteranceId) const;

  QPointer<SpeechCommandEngine> engine_;
  VoiceCommandTarget* target_ = nullptr;
  State state_ = State::Idle;
  bool videoIsOpen_ = false;
  bool pushToTalkActive_ = false;
  VoiceOnsetClock onsetClock_;
  QTimer onsetSampleTimer_;
  QHash<int, qint64> onsetMarkByUtterance_;
  std::optional<int> activeUtteranceId_;
  QString feedbackText_;
  QString heardText_;
  SpeechMatchStatus lastMatchStatus_ = SpeechMatchStatus::Empty;
  VoiceFeedbackKind feedbackKind_ = VoiceFeedbackKind::None;
};
