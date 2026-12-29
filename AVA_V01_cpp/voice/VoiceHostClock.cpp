#include "VoiceHostClock.h"

#include <QElapsedTimer>

#include <mutex>

qint64 voiceHostTimeMs() {
  static std::once_flag startClock;
  static QElapsedTimer clock;
  std::call_once(startClock, []() { clock.start(); });
  return clock.elapsed();
}
