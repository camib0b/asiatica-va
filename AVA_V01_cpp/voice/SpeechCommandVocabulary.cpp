#include "SpeechCommandVocabulary.h"

#include "SpeechCommandNormalizer.h"

#include "../i18n/AppLocale.h"
#include "../state/EventCatalog.h"
#include "../state/EventLabelResolver.h"

#include <QSet>

namespace SpeechCommandVocabulary {
namespace {

constexpr int kMaxContextualPhrases = 100;

void appendUniquePhrase(SpeechCommandVocabularySnapshot* snapshot, QSet<QString>* seenKeys,
                        const QString& rawPhrase, const QString& display, SpeechCommandKind kind,
                        EventCatalog::EventId eventId, const QString& followUpCanonicalName) {
  const QString normalized = SpeechCommandNormalizer::normalize(rawPhrase);
  if (normalized.isEmpty()) return;
  const QString key = normalized + QLatin1Char('|') + QString::number(static_cast<int>(kind)) +
                      QLatin1Char('|') + QString::number(static_cast<int>(eventId)) + QLatin1Char('|') +
                      followUpCanonicalName;
  if (seenKeys->contains(key)) return;
  seenKeys->insert(key);

  SpeechCommandVocabularySnapshot::Phrase phrase;
  phrase.normalized = normalized;
  phrase.display = display.isEmpty() ? rawPhrase.trimmed() : display;
  phrase.kind = kind;
  phrase.eventId = eventId;
  phrase.followUpCanonicalName = followUpCanonicalName;
  snapshot->phrases.append(phrase);

  if (snapshot->contextualRecognizerPhrases.size() < kMaxContextualPhrases &&
      !snapshot->contextualRecognizerPhrases.contains(rawPhrase.trimmed())) {
    snapshot->contextualRecognizerPhrases.append(rawPhrase.trimmed());
  }
}

void appendMainEventPhrases(SpeechCommandVocabularySnapshot* snapshot, QSet<QString>* seenKeys,
                            const EventCatalog::Node& node,
                            const EventLabelOverrides::Table& overrides) {
  if (overrides.hidden(node.id)) return;

  const QString english = EventCatalog::canonicalName(node.id);
  const QString spanish = EventCatalog::labelForId(node.id, true);
  const QString display = EventLabelResolver::labelForId(node.id, overrides);
  appendUniquePhrase(snapshot, seenKeys, english, display, SpeechCommandKind::MainEvent, node.id,
                     QString());
  appendUniquePhrase(snapshot, seenKeys, spanish, display, SpeechCommandKind::MainEvent, node.id,
                     QString());
  if (overrides.hasLabel(node.id)) {
    appendUniquePhrase(snapshot, seenKeys, overrides.label(node.id), display,
                       SpeechCommandKind::MainEvent, node.id, QString());
  }
  if (node.displayLabel && node.displayLabel[0] != '\0') {
    appendUniquePhrase(snapshot, seenKeys, QString::fromUtf8(node.displayLabel), display,
                       SpeechCommandKind::MainEvent, node.id, QString());
  }
  for (const QString& synonym : synonymsForMainEvent(node.id)) {
    appendUniquePhrase(snapshot, seenKeys, synonym, display, SpeechCommandKind::MainEvent, node.id,
                       QString());
  }
}

void appendFixedCommand(SpeechCommandVocabularySnapshot* snapshot, QSet<QString>* seenKeys,
                        const QStringList& phrases, const QString& display, SpeechCommandKind kind) {
  for (const QString& phrase : phrases) {
    appendUniquePhrase(snapshot, seenKeys, phrase, display, kind, EventCatalog::EventId::None,
                       QString());
  }
}

}  // namespace

QStringList synonymsForMainEvent(EventCatalog::EventId eventId) {
  switch (eventId) {
    case EventCatalog::EventId::Goal:
      return {QStringLiteral("gol"), QStringLiteral("goal")};
    case EventCatalog::EventId::Shot:
      return {QStringLiteral("tiro"), QStringLiteral("shot"), QStringLiteral("disparo"),
              QStringLiteral("shoot")};
    case EventCatalog::EventId::PenaltyCorner:
      // Chilean coaches say corto and also the English hockey word corner.
      // Flick and push stay follow-ups and are not aliases of a top-level event.
      return {QStringLiteral("corto"), QStringLiteral("corner corto"), QStringLiteral("corner"),
              QStringLiteral("córner"), QStringLiteral("penalty corner"), QStringLiteral("pc")};
    case EventCatalog::EventId::PenaltyCornerFoul:
      return {QStringLiteral("falta pc"), QStringLiteral("falta de corto"),
              QStringLiteral("pc foul")};
    case EventCatalog::EventId::Card:
      return {QStringLiteral("tarjeta"), QStringLiteral("card")};
    case EventCatalog::EventId::Pass:
      return {QStringLiteral("pase"), QStringLiteral("pass")};
    case EventCatalog::EventId::CircleEntry:
      return {QStringLiteral("ingreso area"), QStringLiteral("ingreso al area"),
              QStringLiteral("entrada al area"), QStringLiteral("circle entry")};
    case EventCatalog::EventId::SixteenYard:
      return {QStringLiteral("16 yardas"), QStringLiteral("dieciseis yardas"),
              QStringLiteral("sixteen yard"), QStringLiteral("16 yd"), QStringLiteral("16yd")};
    case EventCatalog::EventId::FiftyYard:
      return {QStringLiteral("50 yardas"), QStringLiteral("cincuenta yardas"),
              QStringLiteral("fifty yard"), QStringLiteral("50 yd"), QStringLiteral("50yd")};
    case EventCatalog::EventId::SeventyFiveYard:
      return {QStringLiteral("75 yardas"), QStringLiteral("setenta y cinco yardas"),
              QStringLiteral("seventy five yard"), QStringLiteral("75 yd"),
              QStringLiteral("75yd")};
    case EventCatalog::EventId::Turnover:
      return {QStringLiteral("perdida"), QStringLiteral("pérdida"), QStringLiteral("turnover")};
    case EventCatalog::EventId::Special:
      return {QStringLiteral("especial"), QStringLiteral("special")};
    case EventCatalog::EventId::PenaltyStroke:
      return {QStringLiteral("penal"), QStringLiteral("penalty stroke"), QStringLiteral("ps")};
    case EventCatalog::EventId::Shootout:
      return {QStringLiteral("shootout"), QStringLiteral("shoot out"), QStringLiteral("penales"),
              QStringLiteral("so"), QStringLiteral("s o")};
    default:
      return {};
  }
}

QStringList synonymsForFollowUp(EventCatalog::EventId) {
  // v1 does not speak follow-ups. Catalog names such as Gol and Pase collide
  // with main events, and Back/Forward collide with seek.
  return {};
}

QStringList playbackAndGameControlPhrases() {
  return {
      QStringLiteral("play"),
      QStringLiteral("pause"),
      QStringLiteral("reproducir"),
      QStringLiteral("pausa"),
      QStringLiteral("back"),
      QStringLiteral("atras"),
      QStringLiteral("atrás"),
      QStringLiteral("forward"),
      QStringLiteral("adelante"),
      QStringLiteral("jump back"),
      QStringLiteral("mas atras"),
      QStringLiteral("más atrás"),
      QStringLiteral("jump forward"),
      QStringLiteral("mas adelante"),
      QStringLiteral("más adelante"),
      QStringLiteral("start game"),
      QStringLiteral("iniciar partido"),
      QStringLiteral("next quarter"),
      QStringLiteral("siguiente cuarto"),
      QStringLiteral("end game"),
      QStringLiteral("fin del partido"),
  };
}

SpeechCommandVocabularySnapshot buildSnapshot(const EventLabelOverrides::Table& overrides,
                                              const QStringList& /*visibleFollowUpCanonicalNames*/,
                                              bool /*followUpFlowOpen*/) {
  SpeechCommandVocabularySnapshot snapshot;
  QSet<QString> seenKeys;

  const int gridCount = EventCatalog::buttonGridCount();
  for (int index = 0; index < gridCount; ++index) {
    appendMainEventPhrases(&snapshot, &seenKeys, EventCatalog::buttonGridNodeAt(index), overrides);
  }

  appendFixedCommand(&snapshot, &seenKeys,
                     {QStringLiteral("play"), QStringLiteral("reproducir")},
                     AppLocale::trUi("voice.action_play"), SpeechCommandKind::Play);
  appendFixedCommand(&snapshot, &seenKeys,
                     {QStringLiteral("pause"), QStringLiteral("pausa")},
                     AppLocale::trUi("voice.action_pause"), SpeechCommandKind::Pause);
  appendFixedCommand(&snapshot, &seenKeys,
                     {QStringLiteral("back"), QStringLiteral("atras"), QStringLiteral("rewind")},
                     AppLocale::trUi("voice.action_back"), SpeechCommandKind::SeekSmallBackward);
  appendFixedCommand(&snapshot, &seenKeys,
                     {QStringLiteral("forward"), QStringLiteral("adelante")},
                     AppLocale::trUi("voice.action_forward"), SpeechCommandKind::SeekSmallForward);
  appendFixedCommand(&snapshot, &seenKeys,
                     {QStringLiteral("jump back"), QStringLiteral("mas atras"),
                      QStringLiteral("big back")},
                     AppLocale::trUi("voice.action_jump_back"), SpeechCommandKind::SeekBigBackward);
  appendFixedCommand(&snapshot, &seenKeys,
                     {QStringLiteral("jump forward"), QStringLiteral("mas adelante"),
                      QStringLiteral("big forward")},
                     AppLocale::trUi("voice.action_jump_forward"),
                     SpeechCommandKind::SeekBigForward);
  appendFixedCommand(&snapshot, &seenKeys,
                     {QStringLiteral("start game"), QStringLiteral("iniciar partido")},
                     AppLocale::trUi("voice.action_start_game"), SpeechCommandKind::StartGame);
  appendFixedCommand(&snapshot, &seenKeys,
                     {QStringLiteral("next quarter"), QStringLiteral("siguiente cuarto"),
                      QStringLiteral("end game"), QStringLiteral("fin del partido"),
                      QStringLiteral("terminar partido")},
                     AppLocale::trUi("voice.action_next_quarter"), SpeechCommandKind::NextQuarter);

  return snapshot;
}

}  // namespace SpeechCommandVocabulary
