#include "VoiceHostClock.h"

#include <QElapsedTimer>

qint64 voiceHostTimeMs() {
  static QElapsedTimer clock;
  if (!clock.isValid()) clock.start();
  return clock.elapsed();
}
