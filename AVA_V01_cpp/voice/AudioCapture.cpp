#include "AudioCapture.h"

AudioCapture::AudioCapture(QObject* parent) : QObject(parent) {
  qRegisterMetaType<AudioPcmFrame>("AudioPcmFrame");
}
