#include "SpeechCommandEngine.h"

SpeechCommandEngine::SpeechCommandEngine(QObject* parent) : QObject(parent) {
  qRegisterMetaType<SpeechRecognition>("SpeechRecognition");
}
