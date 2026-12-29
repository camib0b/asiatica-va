#pragma once

#include "../voice/AudioCapture.h"

#include <memory>

/// Owns the Mac microphone. Emits 16 kHz mono PCM frames with host timestamps
/// and voice-activity onset. Transcription never opens the microphone.
class AppleAudioCapture final : public AudioCapture {
  Q_OBJECT

public:
  explicit AppleAudioCapture(QObject* parent = nullptr);
  ~AppleAudioCapture() override;

  bool isAvailable() const override;
  bool isCapturing() const override;
  void requestPermission() override;
  void startCapture() override;
  void stopCapture() override;

private:
  class Private;
  std::unique_ptr<Private> private_;
};
