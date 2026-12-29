#include "SpeechCommandMatcher.h"

#include "SpeechCommandNormalizer.h"

#include <QHash>
#include <QSet>

namespace SpeechCommandMatcher {
namespace {

struct Candidate {
  SpeechCommandVocabularySnapshot::Phrase phrase;
  bool exact = false;
};

bool sameAction(const SpeechCommandVocabularySnapshot::Phrase& left,
                const SpeechCommandVocabularySnapshot::Phrase& right) {
  return left.kind == right.kind && left.eventId == right.eventId &&
         left.followUpCanonicalName == right.followUpCanonicalName;
}

QString actionKey(const SpeechCommandVocabularySnapshot::Phrase& phrase) {
  return QString::number(static_cast<int>(phrase.kind)) + QLatin1Char('|') +
         QString::number(static_cast<int>(phrase.eventId)) + QLatin1Char('|') +
         phrase.followUpCanonicalName;
}

}  // namespace

SpeechCommandMatch match(const SpeechRecognition& recognition,
                         const SpeechCommandVocabularySnapshot& vocabulary) {
  SpeechCommandMatch result;
  result.heardText = recognition.text.trimmed();

  const QString spoken = SpeechCommandNormalizer::normalize(recognition.text);
  if (spoken.isEmpty()) {
    result.status = SpeechMatchStatus::Empty;
    return result;
  }

  if (recognition.confidence >= 0.0 && recognition.confidence < kMinimumAcceptedConfidence) {
    result.status = SpeechMatchStatus::LowConfidence;
    return result;
  }

  QList<Candidate> exactCandidates;
  QList<Candidate> tolerantCandidates;
  for (const SpeechCommandVocabularySnapshot::Phrase& phrase : vocabulary.phrases) {
    if (spoken == phrase.normalized) {
      exactCandidates.append(Candidate{phrase, true});
      continue;
    }
    if (SpeechCommandNormalizer::phrasesMatchTolerantly(spoken, phrase.normalized)) {
      tolerantCandidates.append(Candidate{phrase, false});
    }
  }

  const QList<Candidate>& candidates = exactCandidates.isEmpty() ? tolerantCandidates : exactCandidates;
  if (candidates.isEmpty()) {
    result.status = SpeechMatchStatus::NotUnderstood;
    return result;
  }

  QHash<QString, SpeechCommandVocabularySnapshot::Phrase> uniqueActions;
  for (const Candidate& candidate : candidates) {
    uniqueActions.insert(actionKey(candidate.phrase), candidate.phrase);
  }
  if (uniqueActions.size() != 1) {
    result.status = SpeechMatchStatus::Ambiguous;
    return result;
  }

  const SpeechCommandVocabularySnapshot::Phrase chosen = uniqueActions.cbegin().value();
  // uniqueActions has exactly one entry; cbegin is the match, not a miss.
  result.status = SpeechMatchStatus::Matched;
  result.kind = chosen.kind;
  result.eventId = chosen.eventId;
  result.followUpCanonicalName = chosen.followUpCanonicalName;
  result.actionLabel = chosen.display;
  return result;
}

}  // namespace SpeechCommandMatcher
