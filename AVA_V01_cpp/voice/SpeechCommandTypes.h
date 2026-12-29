#pragma once

#include "../state/EventCatalog.h"

#include <QString>
#include <QStringList>

enum class SpeechCommandKind {
  None = 0,
  MainEvent,
  FollowUp,
  StartGame,
  NextQuarter,
  CancelFollowUp,
  Play,
  Pause,
  SeekSmallBackward,
  SeekSmallForward,
  SeekBigBackward,
  SeekBigForward,
};

enum class SpeechMatchStatus {
  Matched = 0,
  NotUnderstood,
  Ambiguous,
  LowConfidence,
  Empty,
};

enum class VoiceFeedbackKind {
  None = 0,
  Idle,
  Listening,
  Hearing,
  Acted,
  CouldNotAct,
  NotUnderstood,
  PermissionDenied,
  Unavailable,
};

struct SpeechCommandMatch {
  SpeechMatchStatus status = SpeechMatchStatus::NotUnderstood;
  SpeechCommandKind kind = SpeechCommandKind::None;
  EventCatalog::EventId eventId = EventCatalog::EventId::None;
  QString followUpCanonicalName;
  QString heardText;
  QString actionLabel;
};

/// Snapshot the matcher needs. Built from EventCatalog, label overrides, and
/// the playback and period phrases that already exist on the keyboard.
struct SpeechCommandVocabularySnapshot {
  struct Phrase {
    QString normalized;
    QString display;
    SpeechCommandKind kind = SpeechCommandKind::None;
    EventCatalog::EventId eventId = EventCatalog::EventId::None;
    QString followUpCanonicalName;
  };

  QList<Phrase> phrases;
  QStringList contextualRecognizerPhrases;
};
