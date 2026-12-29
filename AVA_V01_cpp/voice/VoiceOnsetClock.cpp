#include "VoiceOnsetClock.h"

namespace {
constexpr int kMaximumSampleCount = 400;
}

void VoiceOnsetClock::clear() { samples_.clear(); }

void VoiceOnsetClock::recordSample(qint64 hostTimeMs, qint64 videoPositionMs, bool isPlaying) {
  if (!samples_.isEmpty() && hostTimeMs < samples_.constLast().hostTimeMs) {
    return;
  }
  samples_.append(Sample{hostTimeMs, videoPositionMs, isPlaying});
  if (samples_.size() > kMaximumSampleCount) {
    samples_.remove(0, samples_.size() - kMaximumSampleCount);
  }
}

qint64 VoiceOnsetClock::videoPositionAt(qint64 hostTimeMs, qint64 fallbackPositionMs) const {
  if (samples_.isEmpty()) return fallbackPositionMs;

  int chosenIndex = 0;
  for (int index = 0; index < samples_.size(); ++index) {
    if (samples_.at(index).hostTimeMs <= hostTimeMs) {
      chosenIndex = index;
    } else {
      break;
    }
  }

  const Sample& sample = samples_.at(chosenIndex);
  if (!sample.isPlaying) return sample.videoPositionMs;

  const qint64 elapsedMs = hostTimeMs - sample.hostTimeMs;
  if (elapsedMs <= 0) return sample.videoPositionMs;
  return sample.videoPositionMs + elapsedMs;
}
