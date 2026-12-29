#pragma once

#include <QVector>

/// Maps a speech-onset host time onto the video position that was showing then.
/// Samples are recorded while the microphone is open so a pause or seek between
/// speaking and the final transcript cannot move the tag.
class VoiceOnsetClock {
public:
  struct Sample {
    qint64 hostTimeMs = 0;
    qint64 videoPositionMs = 0;
    bool isPlaying = false;
  };

  void clear();
  void recordSample(qint64 hostTimeMs, qint64 videoPositionMs, bool isPlaying);
  qint64 videoPositionAt(qint64 hostTimeMs, qint64 fallbackPositionMs) const;

  int sampleCount() const { return samples_.size(); }

private:
  QVector<Sample> samples_;
};
