#pragma once

#include "SpeechCommandTypes.h"
#include "SpeechRecognition.h"

namespace SpeechCommandMatcher {

inline constexpr double kMinimumAcceptedConfidence = 0.35;

/// Match recognised speech against the current vocabulary snapshot.
/// Low-confidence and ambiguous inputs never produce an action.
SpeechCommandMatch match(const SpeechRecognition& recognition,
                         const SpeechCommandVocabularySnapshot& vocabulary);

}  // namespace SpeechCommandMatcher
