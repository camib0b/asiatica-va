#pragma once

#include "SpeechCommandEngine.h"

#include <memory>

/// Apple on-device engine on macOS. Unavailable stub everywhere else.
/// The caller owns the engine. Do not also give it a Qt parent.
std::unique_ptr<SpeechCommandEngine> createSpeechCommandEngine();
