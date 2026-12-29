#include "TranscriptionEngine.h"

TranscriptionEngine::TranscriptionEngine(QObject* parent) : QObject(parent) {
  qRegisterMetaType<SpeechRecognition>("SpeechRecognition");
}
