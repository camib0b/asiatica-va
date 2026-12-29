#include "SpeechCommandDispatcher.h"

namespace SpeechCommandDispatcher {
namespace {

class PendingVoiceMarkGuard {
public:
  explicit PendingVoiceMarkGuard(VoiceCommandTarget* target) : target_(target) {}
  ~PendingVoiceMarkGuard() {
    if (target_) target_->clearPendingVoiceMarkMs();
  }

  PendingVoiceMarkGuard(const PendingVoiceMarkGuard&) = delete;
  PendingVoiceMarkGuard& operator=(const PendingVoiceMarkGuard&) = delete;

private:
  VoiceCommandTarget* target_ = nullptr;
};

bool isTaggingCommand(SpeechCommandKind kind) {
  return kind == SpeechCommandKind::MainEvent || kind == SpeechCommandKind::StartGame ||
         kind == SpeechCommandKind::NextQuarter;
}

bool isPlaybackCommand(SpeechCommandKind kind) {
  return kind == SpeechCommandKind::Play || kind == SpeechCommandKind::Pause ||
         kind == SpeechCommandKind::SeekSmallBackward ||
         kind == SpeechCommandKind::SeekSmallForward ||
         kind == SpeechCommandKind::SeekBigBackward || kind == SpeechCommandKind::SeekBigForward;
}

bool needsOnsetMark(SpeechCommandKind kind) {
  return kind == SpeechCommandKind::MainEvent || kind == SpeechCommandKind::StartGame ||
         kind == SpeechCommandKind::NextQuarter;
}

}  // namespace

SpeechDispatchResult dispatch(const SpeechCommandMatch& match, VoiceCommandTarget* target,
                              qint64 speechOnsetMarkMs, bool hasSpeechOnsetMark) {
  SpeechDispatchResult result;
  result.actionLabel = match.actionLabel;
  if (!target || match.status != SpeechMatchStatus::Matched) return result;
  if (!target->voiceCommandsAreAllowed()) return result;

  if (isTaggingCommand(match.kind) && !target->taggingSurfaceIsActive()) return result;
  if (isPlaybackCommand(match.kind) && !target->playbackSurfaceIsActive()) return result;
  // A tagging command without an onset mark would stamp the video position at
  // recognition time. Refuse it so recognizer latency cannot move the clip.
  if (needsOnsetMark(match.kind) && !hasSpeechOnsetMark) return result;

  PendingVoiceMarkGuard markGuard(target);
  if (needsOnsetMark(match.kind)) {
    target->setPendingVoiceMarkMs(speechOnsetMarkMs);
  }

  switch (match.kind) {
    case SpeechCommandKind::MainEvent:
      result.performed = target->activateMainEvent(match.eventId);
      break;
    case SpeechCommandKind::FollowUp:
      result.performed = target->activateFollowUp(match.followUpCanonicalName);
      break;
    case SpeechCommandKind::StartGame:
      result.performed = target->activateStartGame();
      break;
    case SpeechCommandKind::NextQuarter:
      result.performed = target->activateNextQuarter();
      break;
    case SpeechCommandKind::CancelFollowUp:
      result.performed = target->cancelFollowUpFlow();
      break;
    case SpeechCommandKind::Play:
      result.performed = target->play();
      break;
    case SpeechCommandKind::Pause:
      result.performed = target->pause();
      break;
    case SpeechCommandKind::SeekSmallBackward:
      result.performed = target->seekSmallBackward();
      break;
    case SpeechCommandKind::SeekSmallForward:
      result.performed = target->seekSmallForward();
      break;
    case SpeechCommandKind::SeekBigBackward:
      result.performed = target->seekBigBackward();
      break;
    case SpeechCommandKind::SeekBigForward:
      result.performed = target->seekBigForward();
      break;
    case SpeechCommandKind::None:
      break;
  }

  return result;
}

}  // namespace SpeechCommandDispatcher
