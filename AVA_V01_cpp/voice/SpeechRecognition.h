#pragma once

#include <QMetaType>
#include <QString>

/// One recognition hypothesis from any SpeechCommandEngine.
/// Parsing and dispatch read only this record. They never inspect the engine.
struct SpeechRecognition {
  QString text;
  /// 0..1 when the engine reports a usable score. Negative means unknown.
  /// A missing score is not treated as low confidence.
  double confidence = -1.0;
  bool isFinal = false;
};

Q_DECLARE_METATYPE(SpeechRecognition)
