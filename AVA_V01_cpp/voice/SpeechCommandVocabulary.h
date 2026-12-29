#pragma once

#include "SpeechCommandTypes.h"

#include "../state/EventLabelOverrides.h"

#include <QStringList>

namespace SpeechCommandVocabulary {

/// Extra spoken forms that are not catalog labels. Catalog English and Spanish
/// names stay the source of truth; this table only adds coach synonyms.
QStringList synonymsForMainEvent(EventCatalog::EventId eventId);
QStringList synonymsForFollowUp(EventCatalog::EventId eventId);

/// Playback, period, and cancel phrases. Independent of the event catalog.
QStringList playbackAndGameControlPhrases();

SpeechCommandVocabularySnapshot buildSnapshot(const EventLabelOverrides::Table& overrides,
                                              const QStringList& visibleFollowUpCanonicalNames,
                                              bool followUpFlowOpen);

}  // namespace SpeechCommandVocabulary
