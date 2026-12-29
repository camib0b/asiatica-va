#include "UnavailableSpeechCommandEngine.h"

UnavailableSpeechCommandEngine::UnavailableSpeechCommandEngine(QObject* parent)
    : SpeechCommandEngine(parent) {}

bool UnavailableSpeechCommandEngine::isAvailable() const { return false; }

bool UnavailableSpeechCommandEngine::isListening() const { return false; }

void UnavailableSpeechCommandEngine::setContextualPhrases(const QStringList&) {}

void UnavailableSpeechCommandEngine::setRecognitionLanguage(AppLocale::Language) {}

void UnavailableSpeechCommandEngine::requestPermissions() {
  emit permissionFinished(false, QStringLiteral("unavailable"));
}

void UnavailableSpeechCommandEngine::startListening() {
  emit listeningFailed(QStringLiteral("unavailable"));
}

void UnavailableSpeechCommandEngine::stopListening() { emit listeningStopped(); }
