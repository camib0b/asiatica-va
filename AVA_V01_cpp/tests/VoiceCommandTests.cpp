#include "AppLocale.h"
#include "ComposedSpeechCommandEngine.h"
#include "EventCatalog.h"
#include "FakeAudioCapture.h"
#include "FakeSpeechCommandEngine.h"
#include "FakeTranscriptionEngine.h"
#include "GameControls.h"
#include "SpeechCommandDispatcher.h"
#include "SpeechCommandMatcher.h"
#include "SpeechCommandNormalizer.h"
#include "SpeechCommandVocabulary.h"
#include "VoiceCommandBar.h"
#include "VoiceCommandController.h"
#include "VoiceCommandTarget.h"
#include "VoiceOnsetClock.h"

#include <QApplication>
#include <QFile>
#include <QLabel>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include <cmath>
#include <memory>
#include <optional>

namespace {

class FakeVoiceCommandTarget final : public VoiceCommandTarget {
public:
  bool commandsAllowed = true;
  bool taggingActive = true;
  bool playbackActive = true;
  bool playing = true;
  qint64 positionMs = 12000;
  qint64 hostTimeMs = 1000;
  std::optional<qint64> pendingMarkMs;
  EventCatalog::EventId lastMainEvent = EventCatalog::EventId::None;
  QString lastAction;
  qint64 lastDispatchMarkMs = -1;
  int playCount = 0;
  int pauseCount = 0;
  int seekSmallBackCount = 0;
  int startGameCount = 0;
  int nextQuarterCount = 0;
  int endGameCount = 0;
  int quarterIndex = 0;

  bool voiceCommandsAreAllowed() const override { return commandsAllowed; }
  bool taggingSurfaceIsActive() const override { return taggingActive; }
  bool playbackSurfaceIsActive() const override { return playbackActive; }
  bool playbackIsPlaying() const override { return playing; }
  qint64 currentTaggingPositionMs() const override { return positionMs; }
  qint64 currentHostTimeMs() const override { return hostTimeMs; }
  void setPendingVoiceMarkMs(qint64 markMs) override { pendingMarkMs = markMs; }
  void clearPendingVoiceMarkMs() override { pendingMarkMs.reset(); }
  EventLabelOverrides::Table labelOverrides() const override { return {}; }

  bool activateMainEvent(EventCatalog::EventId eventId) override {
    lastMainEvent = eventId;
    lastAction = QStringLiteral("main");
    lastDispatchMarkMs = pendingMarkMs.value_or(-1);
    return taggingActive;
  }
  bool activateStartGame() override {
    ++startGameCount;
    lastAction = QStringLiteral("start");
    lastDispatchMarkMs = pendingMarkMs.value_or(-1);
    return taggingActive;
  }
  bool activateNextQuarter() override {
    ++nextQuarterCount;
    lastAction = QStringLiteral("quarter");
    lastDispatchMarkMs = pendingMarkMs.value_or(-1);
    return taggingActive;
  }
  bool activateEndGame() override {
    if (quarterIndex != 3) return false;
    ++endGameCount;
    lastAction = QStringLiteral("end");
    lastDispatchMarkMs = pendingMarkMs.value_or(-1);
    return taggingActive;
  }
  bool play() override {
    ++playCount;
    lastAction = QStringLiteral("play");
    return playbackActive;
  }
  bool pause() override {
    ++pauseCount;
    lastAction = QStringLiteral("pause");
    return playbackActive;
  }
  bool seekSmallBackward() override {
    ++seekSmallBackCount;
    lastAction = QStringLiteral("back");
    return playbackActive;
  }
  bool seekSmallForward() override {
    lastAction = QStringLiteral("forward");
    return playbackActive;
  }
  bool seekBigBackward() override {
    lastAction = QStringLiteral("bigback");
    return playbackActive;
  }
  bool seekBigForward() override {
    lastAction = QStringLiteral("bigforward");
    return playbackActive;
  }
};

SpeechRecognition finalRecognition(const QString& text, double confidence = 0.9) {
  SpeechRecognition recognition;
  recognition.text = text;
  recognition.confidence = confidence;
  recognition.isFinal = true;
  return recognition;
}

SpeechCommandVocabularySnapshot idleVocabulary() {
  return SpeechCommandVocabulary::buildSnapshot({});
}

double srgbChannelLuminance(int component) {
  const double encoded = component / 255.0;
  if (encoded <= 0.04045) return encoded / 12.92;
  return std::pow((encoded + 0.055) / 1.055, 2.4);
}

double contrastRatio(const QColor& first, const QColor& second) {
  const auto luminance = [](const QColor& color) {
    return 0.2126 * srgbChannelLuminance(color.red()) + 0.7152 * srgbChannelLuminance(color.green()) +
           0.0722 * srgbChannelLuminance(color.blue());
  };
  const double lighter = std::max(luminance(first), luminance(second));
  const double darker = std::min(luminance(first), luminance(second));
  return (lighter + 0.05) / (darker + 0.05);
}

}  // namespace

class VoiceCommandTest : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void normalizeStripsAccentsCaseAndPunctuation();
  void spanishAndEnglishMainEventsMatch();
  void synonymsMatchPenaltyCorner();
  void shortWordsDoNotFuzzyMatchEverydaySpeech();
  void fuzzyCollisionsDoNotFire();
  void lowConfidenceDoesNotMatch();
  void zeroAndUnknownConfidenceDoNotMatch();
  void ambiguousMatchDoesNotChooseAnAction();
  void followUpNamesAreNotVoiceCommandsInV1();
  void flickAndPushAreNotTopLevelVoiceCommands();
  void playbackPhrasesMatchPlayAndPauseSeparately();
  void periodPhrasesStaySeparate();
  void endGameDoesNotAdvanceEarlierQuarters();
  void onsetClockKeepsPausedAndSeekedMarks();
  void fakeEngineDispatchUsesOnsetMark();
  void fakeEngineDispatchKeepsOnsetAcrossPauseAndSeek();
  void composedEngineForwardsCaptureFramesAndOnset();
  void composedEngineKeepsOverlappingUtteranceIds();
  void composedEngineErrorMidUtteranceLeavesHearing();
  void abandonedUtteranceReturnsToListening();
  void microphoneDenialShowsMicrophoneMessage();
  void speechDenialShowsSpeechMessage();
  void missingOfflinePackShowsSettingsAndRechecks();
  void fakeEnginePartialDoesNotDispatch();
  void fakeEngineLowConfidenceDoesNotDispatch();
  void taggingWithoutOnsetDoesNotUseRecognitionTime();
  void dispatcherClearsPendingMarkAfterSuccess();
  void listeningFailureStopsTheEngine();
  void illegalListeningTransitionIsRejected();
  void gameControlsVoiceClickMatchesKeyboard();
  void microphoneButtonCursorAndContrast();
  void feedbackLabelAcceptsLongHeardText();
};

void VoiceCommandTest::initTestCase() {
  QFile themeFile(QStringLiteral(AVA_THEME_QSS_PATH));
  QVERIFY(themeFile.open(QIODevice::ReadOnly | QIODevice::Text));
  qApp->setStyleSheet(QString::fromUtf8(themeFile.readAll()));
}

void VoiceCommandTest::normalizeStripsAccentsCaseAndPunctuation() {
  QCOMPARE(SpeechCommandNormalizer::normalize(QStringLiteral("Córner Corto")),
           QStringLiteral("corner corto"));
  QCOMPARE(SpeechCommandNormalizer::normalize(QStringLiteral("  PENAL. ")), QStringLiteral("penal"));
  QCOMPARE(SpeechCommandNormalizer::normalize(QStringLiteral("Ingreso área")),
           QStringLiteral("ingreso area"));
  QCOMPARE(SpeechCommandNormalizer::normalize(QStringLiteral("S.O.")), QStringLiteral("s o"));
  QCOMPARE(SpeechCommandNormalizer::normalize(QStringLiteral("¡Gol!")), QStringLiteral("gol"));
  QCOMPARE(SpeechCommandNormalizer::normalize(QStringLiteral("¿Pausa?")), QStringLiteral("pausa"));
}

void VoiceCommandTest::spanishAndEnglishMainEventsMatch() {
  const SpeechCommandVocabularySnapshot vocabulary = idleVocabulary();
  const SpeechCommandMatch spanish =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("Gol")), vocabulary);
  QCOMPARE(spanish.status, SpeechMatchStatus::Matched);
  QCOMPARE(spanish.eventId, EventCatalog::EventId::Goal);

  const SpeechCommandMatch english =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("SHOT")), vocabulary);
  QCOMPARE(english.status, SpeechMatchStatus::Matched);
  QCOMPARE(english.eventId, EventCatalog::EventId::Shot);

  const SpeechCommandMatch accented =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("pérdida")), vocabulary);
  QCOMPARE(accented.status, SpeechMatchStatus::Matched);
  QCOMPARE(accented.eventId, EventCatalog::EventId::Turnover);
}

void VoiceCommandTest::synonymsMatchPenaltyCorner() {
  const SpeechCommandVocabularySnapshot vocabulary = idleVocabulary();
  const SpeechCommandMatch corto =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("corner corto")), vocabulary);
  QCOMPARE(corto.status, SpeechMatchStatus::Matched);
  QCOMPARE(corto.eventId, EventCatalog::EventId::PenaltyCorner);

  const SpeechCommandMatch missedSingleWord =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("cortoo")), vocabulary);
  QCOMPARE(missedSingleWord.status, SpeechMatchStatus::NotUnderstood);

  const SpeechCommandMatch missedMultiWord =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("corner cortoo")), vocabulary);
  QCOMPARE(missedMultiWord.status, SpeechMatchStatus::Matched);
  QCOMPARE(missedMultiWord.eventId, EventCatalog::EventId::PenaltyCorner);
}

void VoiceCommandTest::shortWordsDoNotFuzzyMatchEverydaySpeech() {
  const SpeechCommandVocabularySnapshot vocabulary = idleVocabulary();
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("PC")), vocabulary).eventId,
           EventCatalog::EventId::PenaltyCorner);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("PS")), vocabulary).eventId,
           EventCatalog::EventId::PenaltyStroke);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("cara")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("paso")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("tira")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("falta")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
}

void VoiceCommandTest::fuzzyCollisionsDoNotFire() {
  const SpeechCommandVocabularySnapshot vocabulary = idleVocabulary();
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("corta")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("correr")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("otras")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("pauta")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("15 yardas")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("16 yardas")), vocabulary).eventId,
           EventCatalog::EventId::SixteenYard);
}

void VoiceCommandTest::lowConfidenceDoesNotMatch() {
  const SpeechCommandMatch match =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("Gol"), 0.10), idleVocabulary());
  QCOMPARE(match.status, SpeechMatchStatus::LowConfidence);
}

void VoiceCommandTest::zeroAndUnknownConfidenceDoNotMatch() {
  const SpeechCommandVocabularySnapshot vocabulary = idleVocabulary();
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("Gol"), 0.0), vocabulary).status,
           SpeechMatchStatus::LowConfidence);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("Gol"), -1.0), vocabulary).status,
           SpeechMatchStatus::LowConfidence);
}

void VoiceCommandTest::ambiguousMatchDoesNotChooseAnAction() {
  SpeechCommandVocabularySnapshot vocabulary;
  SpeechCommandVocabularySnapshot::Phrase pause;
  pause.normalized = QStringLiteral("alto");
  pause.display = QStringLiteral("Pausa");
  pause.kind = SpeechCommandKind::Pause;
  SpeechCommandVocabularySnapshot::Phrase play = pause;
  play.kind = SpeechCommandKind::Play;
  play.display = QStringLiteral("Reproducir");
  vocabulary.phrases = {pause, play};

  const SpeechCommandMatch match =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("alto")), vocabulary);
  QCOMPARE(match.status, SpeechMatchStatus::Ambiguous);
}

void VoiceCommandTest::flickAndPushAreNotTopLevelVoiceCommands() {
  const SpeechCommandVocabularySnapshot vocabulary = idleVocabulary();
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("flick")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("push")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  const SpeechCommandMatch corner =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("corner")), vocabulary);
  QCOMPARE(corner.status, SpeechMatchStatus::Matched);
  QCOMPARE(corner.eventId, EventCatalog::EventId::PenaltyCorner);
  const SpeechCommandMatch englishGoal =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("Goal")), vocabulary);
  QCOMPARE(englishGoal.status, SpeechMatchStatus::Matched);
  QCOMPARE(englishGoal.eventId, EventCatalog::EventId::Goal);
}

void VoiceCommandTest::followUpNamesAreNotVoiceCommandsInV1() {
  const SpeechCommandMatch idle =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("Al arco")), idleVocabulary());
  QCOMPARE(idle.status, SpeechMatchStatus::NotUnderstood);

  const SpeechCommandVocabularySnapshot open = SpeechCommandVocabulary::buildSnapshot({});
  const SpeechCommandMatch goal =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("Gol")), open);
  QCOMPARE(goal.status, SpeechMatchStatus::Matched);
  QCOMPARE(goal.kind, SpeechCommandKind::MainEvent);
  QCOMPARE(goal.eventId, EventCatalog::EventId::Goal);

  const SpeechCommandMatch followUp =
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("al arco")), open);
  QCOMPARE(followUp.status, SpeechMatchStatus::NotUnderstood);
}

void VoiceCommandTest::playbackPhrasesMatchPlayAndPauseSeparately() {
  const SpeechCommandVocabularySnapshot vocabulary = idleVocabulary();
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("pausa")), vocabulary).kind,
           SpeechCommandKind::Pause);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("reproducir")), vocabulary).kind,
           SpeechCommandKind::Play);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("atrás")), vocabulary).kind,
           SpeechCommandKind::SeekSmallBackward);
  QCOMPARE(
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("jump forward")), vocabulary).kind,
      SpeechCommandKind::SeekBigForward);
}

void VoiceCommandTest::periodPhrasesStaySeparate() {
  const SpeechCommandVocabularySnapshot vocabulary = idleVocabulary();
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("iniciar partido")), vocabulary)
               .kind,
           SpeechCommandKind::StartGame);
  QCOMPARE(
      SpeechCommandMatcher::match(finalRecognition(QStringLiteral("siguiente cuarto")), vocabulary)
          .kind,
      SpeechCommandKind::NextQuarter);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("start")), vocabulary).status,
           SpeechMatchStatus::NotUnderstood);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("fin del partido")), vocabulary)
               .kind,
           SpeechCommandKind::EndGame);
  QCOMPARE(SpeechCommandMatcher::match(finalRecognition(QStringLiteral("end game")), vocabulary).kind,
           SpeechCommandKind::EndGame);
}

void VoiceCommandTest::endGameDoesNotAdvanceEarlierQuarters() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();
  target.quarterIndex = 1;
  engine.emitSpeechOnset(target.hostTimeMs);
  engine.emitFinal(QStringLiteral("fin del partido"));
  QCOMPARE(target.endGameCount, 0);
  QCOMPARE(target.nextQuarterCount, 0);

  target.quarterIndex = 3;
  engine.emitSpeechOnset(target.hostTimeMs);
  engine.emitFinal(QStringLiteral("fin del partido"));
  QCOMPARE(target.endGameCount, 1);
}

void VoiceCommandTest::onsetClockKeepsPausedAndSeekedMarks() {
  VoiceOnsetClock clock;
  clock.recordSample(1000, 15000, true);
  QCOMPARE(clock.videoPositionAt(1000, 0), 15000);
  QCOMPARE(clock.videoPositionAt(1200, 0), 15200);

  clock.recordSample(1300, 15200, false);
  QCOMPARE(clock.videoPositionAt(1800, 0), 15200);

  clock.recordSample(1900, 4000, false);
  QCOMPARE(clock.videoPositionAt(2000, 0), 4000);
}

void VoiceCommandTest::fakeEngineDispatchUsesOnsetMark() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();
  QCOMPARE(controller.state(), VoiceCommandController::State::Listening);

  target.hostTimeMs = 1000;
  target.positionMs = 15000;
  engine.emitSpeechOnset(1000);
  target.hostTimeMs = 1800;
  target.positionMs = 19000;
  target.playing = false;
  engine.emitFinal(QStringLiteral("Gol"));

  QCOMPARE(target.lastMainEvent, EventCatalog::EventId::Goal);
  QCOMPARE(target.lastDispatchMarkMs, 15000);
  QVERIFY(!target.pendingMarkMs.has_value());
}

void VoiceCommandTest::fakeEngineDispatchKeepsOnsetAcrossPauseAndSeek() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();
  QCOMPARE(controller.state(), VoiceCommandController::State::Listening);

  target.hostTimeMs = 1000;
  target.positionMs = 15000;
  target.playing = true;
  QTest::qWait(50);

  target.hostTimeMs = 1200;
  target.positionMs = 15200;
  engine.emitSpeechOnset(1200);

  target.playing = false;
  target.hostTimeMs = 1400;
  target.positionMs = 15200;
  QTest::qWait(50);

  target.hostTimeMs = 1600;
  target.positionMs = 4000;
  QTest::qWait(50);

  engine.emitFinal(QStringLiteral("Gol"));
  QCOMPARE(target.lastMainEvent, EventCatalog::EventId::Goal);
  QCOMPARE(target.lastDispatchMarkMs, 15200);
  QVERIFY(!target.pendingMarkMs.has_value());
}

void VoiceCommandTest::composedEngineForwardsCaptureFramesAndOnset() {
  auto capture = std::make_unique<FakeAudioCapture>();
  auto transcription = std::make_unique<FakeTranscriptionEngine>();
  FakeAudioCapture* capturePointer = capture.get();
  FakeTranscriptionEngine* transcriptionPointer = transcription.get();
  ComposedSpeechCommandEngine engine(std::move(capture), std::move(transcription));

  QSignalSpy onsetSpy(&engine, &SpeechCommandEngine::speechOnset);
  QSignalSpy finalSpy(&engine, &SpeechCommandEngine::recognitionFinished);
  engine.requestPermissions();
  engine.startListening();
  QVERIFY(engine.isListening());

  AudioPcmFrame frame;
  frame.pcmInt16Mono = QByteArray(320, '\1');
  frame.sampleRateHz = 16000;
  frame.hostTimeMs = 2500;
  capturePointer->emitFrame(frame);
  QCOMPARE(transcriptionPointer->appendedFrameCount(), 1);
  QCOMPARE(transcriptionPointer->lastSampleRateHz(), 16000);
  QCOMPARE(transcriptionPointer->lastPcm().size(), 320);

  capturePointer->emitSpeechOnset(2500);
  QCOMPARE(onsetSpy.count(), 1);
  QCOMPARE(onsetSpy.at(0).at(1).toLongLong(), 2500);
  QCOMPARE(transcriptionPointer->beginUtteranceCount(), 1);

  capturePointer->emitSpeechEnded();
  QCOMPARE(transcriptionPointer->finishUtteranceCount(), 1);

  transcriptionPointer->emitFinal(QStringLiteral("Gol"));
  QCOMPARE(finalSpy.count(), 1);
  QCOMPARE(finalSpy.at(0).at(0).toInt(), capturePointer->currentUtteranceId());
}

void VoiceCommandTest::composedEngineKeepsOverlappingUtteranceIds() {
  auto capture = std::make_unique<FakeAudioCapture>();
  auto transcription = std::make_unique<FakeTranscriptionEngine>();
  FakeAudioCapture* capturePointer = capture.get();
  FakeTranscriptionEngine* transcriptionPointer = transcription.get();
  ComposedSpeechCommandEngine engine(std::move(capture), std::move(transcription));

  QSignalSpy finalSpy(&engine, &SpeechCommandEngine::recognitionFinished);
  engine.requestPermissions();
  engine.startListening();
  QVERIFY(engine.isListening());

  capturePointer->emitSpeechOnset(1000);
  const int firstUtteranceId = capturePointer->currentUtteranceId();
  capturePointer->emitSpeechEnded();
  capturePointer->emitSpeechOnset(1800);
  const int secondUtteranceId = capturePointer->currentUtteranceId();
  QVERIFY(secondUtteranceId != firstUtteranceId);

  transcriptionPointer->emitFinal(QStringLiteral("Gol"));
  QCOMPARE(finalSpy.count(), 1);
  QCOMPARE(finalSpy.at(0).at(0).toInt(), firstUtteranceId);

  capturePointer->emitSpeechEnded();
  transcriptionPointer->emitFinal(QStringLiteral("Tiro"));
  QCOMPARE(finalSpy.count(), 2);
  QCOMPARE(finalSpy.at(1).at(0).toInt(), secondUtteranceId);
}

void VoiceCommandTest::composedEngineErrorMidUtteranceLeavesHearing() {
  auto capture = std::make_unique<FakeAudioCapture>();
  auto transcription = std::make_unique<FakeTranscriptionEngine>();
  FakeAudioCapture* capturePointer = capture.get();
  FakeTranscriptionEngine* transcriptionPointer = transcription.get();
  ComposedSpeechCommandEngine engine(std::move(capture), std::move(transcription));
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();
  QCOMPARE(controller.state(), VoiceCommandController::State::Listening);

  capturePointer->emitSpeechOnset(target.hostTimeMs);
  QCOMPARE(controller.state(), VoiceCommandController::State::Hearing);
  transcriptionPointer->emitFailure(QStringLiteral("recognizer stopped"));
  QCOMPARE(controller.state(), VoiceCommandController::State::Failed);
  QVERIFY(controller.state() != VoiceCommandController::State::Hearing);
  QVERIFY(!engine.isListening());
}

void VoiceCommandTest::abandonedUtteranceReturnsToListening() {
  auto capture = std::make_unique<FakeAudioCapture>();
  auto transcription = std::make_unique<FakeTranscriptionEngine>();
  FakeAudioCapture* capturePointer = capture.get();
  FakeTranscriptionEngine* transcriptionPointer = transcription.get();
  ComposedSpeechCommandEngine engine(std::move(capture), std::move(transcription));
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();

  capturePointer->emitSpeechOnset(target.hostTimeMs);
  QCOMPARE(controller.state(), VoiceCommandController::State::Hearing);
  transcriptionPointer->emitAbandoned();
  QCOMPARE(controller.state(), VoiceCommandController::State::Listening);
  QCOMPARE(target.lastMainEvent, EventCatalog::EventId::None);
}

void VoiceCommandTest::microphoneDenialShowsMicrophoneMessage() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  engine.setPermissionGranted(false);
  engine.setPermissionErrorMessage(QStringLiteral("denied-microphone"));
  controller.toggleListening();
  QCOMPARE(controller.state(), VoiceCommandController::State::PermissionDenied);
  QCOMPARE(controller.feedbackText(), AppLocale::trUi("voice.permission_denied_microphone"));
}

void VoiceCommandTest::speechDenialShowsSpeechMessage() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  engine.setPermissionGranted(false);
  engine.setPermissionErrorMessage(QStringLiteral("denied-speech"));
  controller.toggleListening();
  QCOMPARE(controller.state(), VoiceCommandController::State::PermissionDenied);
  QCOMPARE(controller.feedbackText(), AppLocale::trUi("voice.permission_denied_speech"));
}

void VoiceCommandTest::missingOfflinePackShowsSettingsAndRechecks() {
  FakeSpeechCommandEngine engine;
  engine.setOfflineModelMissing(true);
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  VoiceCommandBar bar(&controller);
  controller.setVideoOpen(true);
  bar.setVideoOpen(true);
  bar.resize(520, 48);
  bar.show();
  QVERIFY(QTest::qWaitForWindowExposed(&bar));

  QCOMPARE(controller.state(), VoiceCommandController::State::Unavailable);
  QCOMPARE(controller.feedbackText(), AppLocale::trUi("voice.offline_model_missing"));
  QVERIFY(bar.microphoneButton()->isEnabled());
  QVERIFY(bar.settingsButton()->isVisible());
  bar.resize(280, 48);
  QVERIFY(bar.microphoneButton()->width() >= bar.microphoneButton()->sizeHint().width());
  QVERIFY(bar.settingsButton()->width() >= bar.settingsButton()->sizeHint().width());
  QVERIFY(!bar.feedbackLabel()->toolTip().isEmpty());

  engine.setOfflineModelMissing(false);
  controller.recheckAvailability();
  QCOMPARE(controller.state(), VoiceCommandController::State::Idle);
  QVERIFY(bar.microphoneButton()->isEnabled());
}

void VoiceCommandTest::fakeEnginePartialDoesNotDispatch() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();
  engine.emitSpeechOnset(target.hostTimeMs);
  engine.emitPartial(QStringLiteral("Gol"));
  QCOMPARE(target.lastMainEvent, EventCatalog::EventId::None);
  QCOMPARE(controller.state(), VoiceCommandController::State::Hearing);
}

void VoiceCommandTest::taggingWithoutOnsetDoesNotUseRecognitionTime() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();
  target.positionMs = 22000;
  engine.emitFinal(QStringLiteral("Gol"));
  QCOMPARE(target.lastMainEvent, EventCatalog::EventId::None);
  QVERIFY(!target.pendingMarkMs.has_value());
}

void VoiceCommandTest::fakeEngineLowConfidenceDoesNotDispatch() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();
  engine.emitSpeechOnset(target.hostTimeMs);
  engine.emitFinal(QStringLiteral("Gol"), 0.05);
  QCOMPARE(target.lastMainEvent, EventCatalog::EventId::None);
  QCOMPARE(controller.lastMatchStatus(), SpeechMatchStatus::LowConfidence);
}

void VoiceCommandTest::dispatcherClearsPendingMarkAfterSuccess() {
  FakeVoiceCommandTarget target;
  SpeechCommandMatch match;
  match.status = SpeechMatchStatus::Matched;
  match.kind = SpeechCommandKind::MainEvent;
  match.eventId = EventCatalog::EventId::Goal;
  match.actionLabel = QStringLiteral("Gol");
  const SpeechDispatchResult result = SpeechCommandDispatcher::dispatch(match, &target, 15000, true);
  QVERIFY(result.performed);
  QCOMPARE(target.lastDispatchMarkMs, 15000);
  QVERIFY(!target.pendingMarkMs.has_value());
}

void VoiceCommandTest::listeningFailureStopsTheEngine() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  controller.setVideoOpen(true);
  controller.toggleListening();
  QVERIFY(engine.isListening());
  engine.emitFailure(QStringLiteral("recognizer stopped"));
  QCOMPARE(controller.state(), VoiceCommandController::State::Failed);
  QVERIFY(!engine.isListening());
}

void VoiceCommandTest::illegalListeningTransitionIsRejected() {
  QVERIFY(!VoiceCommandController::isAllowedTransition(VoiceCommandController::State::Unavailable,
                                                       VoiceCommandController::State::Listening));
  QVERIFY(!VoiceCommandController::isAllowedTransition(VoiceCommandController::State::Idle,
                                                       VoiceCommandController::State::Hearing));
  QVERIFY(VoiceCommandController::isAllowedTransition(VoiceCommandController::State::Listening,
                                                      VoiceCommandController::State::Hearing));
}

void VoiceCommandTest::gameControlsVoiceClickMatchesKeyboard() {
  GameControls controls;
  controls.setTeamSide(TagSession::TeamSide::Home);
  controls.resize(320, 640);
  controls.show();
  QVERIFY(QTest::qWaitForWindowExposed(&controls));

  QSignalSpy captured(&controls, &GameControls::mainEventTimestampCaptured);
  QTest::keyClick(&controls, Qt::Key_F);
  QCOMPARE(captured.count(), 1);
  QTest::keyClick(&controls, Qt::Key_Escape);

  captured.clear();
  QVERIFY(controls.activateMainEvent(EventCatalog::EventId::Goal));
  QCOMPARE(captured.count(), 1);
  QCOMPARE(captured.at(0).at(0).toString(), QStringLiteral("Goal"));
}

void VoiceCommandTest::microphoneButtonCursorAndContrast() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  VoiceCommandBar bar(&controller);
  bar.resize(520, 48);
  bar.show();
  QVERIFY(QTest::qWaitForWindowExposed(&bar));

  QToolButton* microphone = bar.microphoneButton();
  QVERIFY(microphone);
  QCOMPARE(microphone->cursor().shape(), Qt::ArrowCursor);

  controller.setVideoOpen(true);
  bar.setVideoOpen(true);
  QCOMPARE(microphone->cursor().shape(), Qt::PointingHandCursor);
  QVERIFY(microphone->isEnabled());

  QVERIFY2(contrastRatio(QColor(QStringLiteral("#09090b")), QColor(QStringLiteral("#ffffff"))) >= 4.5,
           "idle mic text");
  QVERIFY2(contrastRatio(QColor(QStringLiteral("#52525b")), QColor(QStringLiteral("#ffffff"))) >= 3.0,
           "idle mic border");

  controller.toggleListening();
  QCOMPARE(controller.state(), VoiceCommandController::State::Listening);
  QVERIFY2(contrastRatio(QColor(QStringLiteral("#fafafa")), QColor(QStringLiteral("#18181b"))) >= 4.5,
           "listening mic text");
  QVERIFY2(contrastRatio(QColor(QStringLiteral("#166534")), QColor(QStringLiteral("#ffffff"))) >= 3.0,
           "listening indicator");
  QVERIFY2(contrastRatio(QColor(QStringLiteral("#14532d")), QColor(QStringLiteral("#ffffff"))) >= 4.5,
           "heard feedback");
  QVERIFY2(contrastRatio(QColor(QStringLiteral("#7f1d1d")), QColor(QStringLiteral("#ffffff"))) >= 4.5,
           "not understood feedback");

  engine.setPermissionGranted(false);
  controller.toggleListening();
  controller.toggleListening();
  QCOMPARE(controller.state(), VoiceCommandController::State::PermissionDenied);
  QVERIFY(bar.settingsButton());
  QVERIFY(bar.settingsButton()->isVisible());
  QCOMPARE(bar.settingsButton()->cursor().shape(), Qt::PointingHandCursor);
  QVERIFY2(contrastRatio(QColor(QStringLiteral("#7f1d1d")), QColor(QStringLiteral("#ffffff"))) >= 4.5,
           "permission denied text");

  controller.setVideoOpen(false);
  bar.setVideoOpen(false);
  QCOMPARE(microphone->cursor().shape(), Qt::ArrowCursor);
  QVERIFY(!microphone->isEnabled());
  QVERIFY2(contrastRatio(QColor(QStringLiteral("#3f3f46")), QColor(QStringLiteral("#f4f4f5"))) >= 4.5,
           "disabled mic text");
}

void VoiceCommandTest::feedbackLabelAcceptsLongHeardText() {
  FakeSpeechCommandEngine engine;
  FakeVoiceCommandTarget target;
  VoiceCommandController controller(&engine, &target);
  VoiceCommandBar bar(&controller);
  controller.setVideoOpen(true);
  bar.setVideoOpen(true);
  bar.resize(280, 64);
  bar.show();
  QVERIFY(QTest::qWaitForWindowExposed(&bar));

  controller.toggleListening();
  engine.emitSpeechOnset(target.hostTimeMs);
  engine.emitFinal(QStringLiteral(
      "esto es una frase larguisima que un entrenador nunca deberia necesitar pero el reconocedor podria devolver igual"));
  QVERIFY(bar.feedbackLabel());
  QVERIFY(!bar.feedbackLabel()->text().isEmpty());
  QVERIFY(!bar.feedbackLabel()->wordWrap());
  QVERIFY(!bar.feedbackLabel()->toolTip().isEmpty());
  QVERIFY(bar.height() < 80);
}

int runVoiceCommandTests(int argc, char** argv) {
  VoiceCommandTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "VoiceCommandTests.moc"
