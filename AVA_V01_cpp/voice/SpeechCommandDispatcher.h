#pragma once

#include "SpeechCommandTypes.h"
#include "VoiceCommandTarget.h"

struct SpeechDispatchResult {
  bool performed = false;
  QString actionLabel;
};

namespace SpeechCommandDispatcher {

/// Runs a matched command through \p target. Tagging commands stamp the mark
/// captured at speech onset before the same click path the keyboard uses.
SpeechDispatchResult dispatch(const SpeechCommandMatch& match, VoiceCommandTarget* target,
                              qint64 speechOnsetMarkMs, bool hasSpeechOnsetMark);

}  // namespace SpeechCommandDispatcher
