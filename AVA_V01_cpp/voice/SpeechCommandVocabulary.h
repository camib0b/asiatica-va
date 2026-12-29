#pragma once

#include "SpeechCommandTypes.h"

#include "../state/EventLabelOverrides.h"

#include <QStringList>

namespace SpeechCommandVocabulary {

/// Extra spoken forms that are not catalog labels. Catalog English and Spanish
/// names stay the source of truth; this table only adds coach synonyms.
QStringList synonymsForMainEvent(EventCatalog::EventId eventId);

SpeechCommandVocabularySnapshot buildSnapshot(const EventLabelOverrides::Table& overrides);

}  // namespace SpeechCommandVocabulary
