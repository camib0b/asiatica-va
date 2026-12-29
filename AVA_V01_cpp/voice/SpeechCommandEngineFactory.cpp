#include "SpeechCommandEngineFactory.h"

#include "UnavailableSpeechCommandEngine.h"

#ifdef __APPLE__
#include "../macos/AppleSpeechCommandEngine.h"
#endif

std::unique_ptr<SpeechCommandEngine> createSpeechCommandEngine() {
#ifdef __APPLE__
  return std::make_unique<AppleSpeechCommandEngine>();
#else
  return std::make_unique<UnavailableSpeechCommandEngine>();
#endif
}
