#pragma once

#include <QString>

namespace SpeechCommandNormalizer {

/// Lowercase, strip accents, turn punctuation into spaces, collapse whitespace.
/// "Córner Corto" and "corner-corto" become "corner corto".
QString normalize(const QString& text);

/// True when \p spoken is close enough to \p phrase for a tolerant match.
/// Single-word commands, number-bearing phrases, and short tokens require an
/// exact normalized match.
bool phrasesMatchTolerantly(const QString& spokenNormalized, const QString& phraseNormalized);

/// Edit distance after normalization. Exposed for tests.
int levenshteinDistance(const QString& left, const QString& right);

}  // namespace SpeechCommandNormalizer
