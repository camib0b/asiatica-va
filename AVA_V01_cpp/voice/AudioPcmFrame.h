#pragma once

#include <QByteArray>
#include <QMetaType>

/// One microphone frame after capture has converted it for transcription.
/// ElevenLabs Scribe realtime expects the same shape: 16-bit mono PCM at 16 kHz,
/// plus the host time of the first sample.
struct AudioPcmFrame {
  QByteArray pcmInt16Mono;
  int sampleRateHz = 16000;
  qint64 hostTimeMs = 0;
};

Q_DECLARE_METATYPE(AudioPcmFrame)
