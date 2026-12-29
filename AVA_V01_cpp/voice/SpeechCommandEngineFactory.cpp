#include "SpeechCommandEngineFactory.h"

#include "ComposedSpeechCommandEngine.h"
#include "UnavailableSpeechCommandEngine.h"

#ifdef __APPLE__
#include "../macos/AppleAudioCapture.h"
#include "../macos/AppleSpeechTranscriptionEngine.h"
#endif

std::unique_ptr<SpeechCommandEngine> createSpeechCommandEngine() {
#ifdef __APPLE__
  return std::make_unique<ComposedSpeechCommandEngine>(
      std::make_unique<AppleAudioCapture>(), std::make_unique<AppleSpeechTranscriptionEngine>());
#else
  return std::make_unique<UnavailableSpeechCommandEngine>();
#endif
}
