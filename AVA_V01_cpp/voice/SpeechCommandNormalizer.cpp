#include "SpeechCommandNormalizer.h"

#include <QChar>
#include <QString>

#include <algorithm>
#include <vector>

namespace SpeechCommandNormalizer {
namespace {

bool isSeparator(QChar character) {
  if (character.isSpace()) return true;
  if (character.isPunct() || character.isSymbol()) return true;
  switch (character.unicode()) {
    case 0x00A1:  // inverted exclamation
    case 0x00BF:  // inverted question
    case 0x2018:
    case 0x2019:
    case 0x201C:
    case 0x201D:
    case 0x2013:
    case 0x2014:
      return true;
    default:
      return false;
  }
}

}  // namespace

QString normalize(const QString& text) {
  const QString decomposed = text.normalized(QString::NormalizationForm_D);
  QString stripped;
  stripped.reserve(decomposed.size());
  for (const QChar character : decomposed) {
    if (character.category() == QChar::Mark_NonSpacing ||
        character.category() == QChar::Mark_SpacingCombining ||
        character.category() == QChar::Mark_Enclosing) {
      continue;
    }
    if (isSeparator(character)) {
      stripped.append(QLatin1Char(' '));
      continue;
    }
    stripped.append(character.toLower());
  }

  QString collapsed;
  collapsed.reserve(stripped.size());
  bool previousWasSpace = true;
  for (const QChar character : stripped) {
    if (character.isSpace()) {
      if (!previousWasSpace) collapsed.append(QLatin1Char(' '));
      previousWasSpace = true;
      continue;
    }
    collapsed.append(character);
    previousWasSpace = false;
  }
  return collapsed.trimmed();
}

int levenshteinDistance(const QString& left, const QString& right) {
  const int leftSize = left.size();
  const int rightSize = right.size();
  if (leftSize == 0) return rightSize;
  if (rightSize == 0) return leftSize;

  std::vector<int> previousRow(static_cast<std::size_t>(rightSize) + 1);
  std::vector<int> currentRow(static_cast<std::size_t>(rightSize) + 1);
  for (int column = 0; column <= rightSize; ++column) {
    previousRow[static_cast<std::size_t>(column)] = column;
  }

  for (int row = 1; row <= leftSize; ++row) {
    currentRow[0] = row;
    const QChar leftCharacter = left.at(row - 1);
    for (int column = 1; column <= rightSize; ++column) {
      const int substitutionCost = leftCharacter == right.at(column - 1) ? 0 : 1;
      const int deletion = previousRow[static_cast<std::size_t>(column)] + 1;
      const int insertion = currentRow[static_cast<std::size_t>(column - 1)] + 1;
      const int substitution = previousRow[static_cast<std::size_t>(column - 1)] + substitutionCost;
      currentRow[static_cast<std::size_t>(column)] = std::min({deletion, insertion, substitution});
    }
    previousRow.swap(currentRow);
  }
  return previousRow[static_cast<std::size_t>(rightSize)];
}

bool containsDigit(const QString& text) {
  for (const QChar character : text) {
    if (character.isDigit()) return true;
  }
  return false;
}

bool phrasesMatchTolerantly(const QString& spokenNormalized, const QString& phraseNormalized) {
  if (spokenNormalized.isEmpty() || phraseNormalized.isEmpty()) return false;
  if (spokenNormalized == phraseNormalized) return true;

  // Single-word commands and any phrase that carries a number must match
  // exactly. One edit turns corto into corta, atras into otras, pausa into
  // pauta, and 16 yardas into 15 yardas.
  if (!spokenNormalized.contains(QLatin1Char(' ')) || !phraseNormalized.contains(QLatin1Char(' ')) ||
      containsDigit(spokenNormalized) || containsDigit(phraseNormalized)) {
    return false;
  }

  const int phraseLength = phraseNormalized.size();
  // Short hockey words (gol, tiro, pase, card, PC) must be heard exactly.
  // One edit would turn pase into paso, or card into cara.
  if (phraseLength <= 4 || spokenNormalized.size() <= 4) return false;

  const int distance = levenshteinDistance(spokenNormalized, phraseNormalized);
  if (phraseLength <= 10) return distance <= 1;
  return distance <= 2;
}

}  // namespace SpeechCommandNormalizer
