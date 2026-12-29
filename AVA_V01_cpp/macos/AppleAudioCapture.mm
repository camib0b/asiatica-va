#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

#include "AppleAudioCapture.h"

#include "../voice/VoiceHostClock.h"

#include <QMetaObject>
#include <QPointer>

#include <algorithm>
#include <cmath>

namespace {

constexpr float kMinimumOnsetRootMeanSquare = 0.012f;
constexpr float kOnsetAboveNoiseFloor = 3.0f;
constexpr float kSilenceAboveNoiseFloor = 1.6f;
constexpr int kSilenceMillisecondsToEndUtterance = 700;
constexpr int kAudioTapFrameCount = 1024;
constexpr double kTranscriptionSampleRateHz = 16000.0;

float rootMeanSquareOfInt16(const int16_t* samples, int sampleCount) {
  if (samples == nullptr || sampleCount <= 0) return 0.0f;
  double sumSquares = 0.0;
  for (int index = 0; index < sampleCount; ++index) {
    const float sample = static_cast<float>(samples[index]) / 32768.0f;
    sumSquares += static_cast<double>(sample) * static_cast<double>(sample);
  }
  return static_cast<float>(std::sqrt(sumSquares / static_cast<double>(sampleCount)));
}

}  // namespace

@interface AvaAppleAudioCaptureSession : NSObject
@property(nonatomic, assign) AppleAudioCapture* owner;
@property(nonatomic, strong) AVAudioEngine* audioEngine;
@property(nonatomic, strong) AVAudioConverter* converter;
@property(nonatomic, strong) AVAudioFormat* transcriptionFormat;
@property(nonatomic, assign) BOOL capturing;
@property(nonatomic, assign) BOOL utteranceOpen;
@property(nonatomic, assign) NSTimeInterval lastSpeechTime;
@property(nonatomic, assign) int currentUtteranceId;
@property(nonatomic, assign) float noiseFloor;
@property(nonatomic, strong) id configurationObserver;
@end

@implementation AvaAppleAudioCaptureSession

- (instancetype)init {
  self = [super init];
  if (self) {
    _audioEngine = [[AVAudioEngine alloc] init];
    _transcriptionFormat =
        [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatInt16
                                         sampleRate:kTranscriptionSampleRateHz
                                           channels:1
                                        interleaved:NO];
    _noiseFloor = 0.004f;
  }
  return self;
}

- (void)emitOnMain:(void (^)(AppleAudioCapture* capture))block {
  AppleAudioCapture* owner = self.owner;
  if (owner == nullptr || block == nil) return;
  QPointer<AppleAudioCapture> guard(owner);
  dispatch_async(dispatch_get_main_queue(), ^{
    if (guard.isNull()) return;
    block(guard.data());
  });
}

- (BOOL)prepareConverterForFormat:(AVAudioFormat*)inputFormat {
  if (inputFormat == nil || self.transcriptionFormat == nil) return NO;
  self.converter = [[AVAudioConverter alloc] initFromFormat:inputFormat
                                                  toFormat:self.transcriptionFormat];
  return self.converter != nil;
}

- (AVAudioPCMBuffer*)convertToTranscriptionFormat:(AVAudioPCMBuffer*)buffer {
  if (buffer == nil || self.converter == nil || self.transcriptionFormat == nil) return nil;
  const double ratio = kTranscriptionSampleRateHz / buffer.format.sampleRate;
  const AVAudioFrameCount capacity =
      static_cast<AVAudioFrameCount>(std::ceil(buffer.frameLength * ratio)) + 32;
  AVAudioPCMBuffer* output =
      [[AVAudioPCMBuffer alloc] initWithPCMFormat:self.transcriptionFormat frameCapacity:capacity];
  if (output == nil) return nil;

  __block BOOL consumedInput = NO;
  NSError* error = nil;
  const AVAudioConverterOutputStatus status = [self.converter
      convertToBuffer:output
                error:&error
   withInputFromBlock:^AVAudioBuffer*(AVAudioPacketCount, AVAudioConverterInputStatus* inputStatus) {
     if (consumedInput) {
       *inputStatus = AVAudioConverterInputStatus_NoDataNow;
       return nil;
     }
     consumedInput = YES;
     *inputStatus = AVAudioConverterInputStatus_HaveData;
     return buffer;
   }];
  if (status == AVAudioConverterOutputStatus_Error || output.frameLength == 0) return nil;
  return output;
}

- (void)handleAudioBuffer:(AVAudioPCMBuffer*)buffer {
  AVAudioPCMBuffer* converted = nil;
  @synchronized(self) {
    converted = [self convertToTranscriptionFormat:buffer];
  }
  if (converted == nil || converted.int16ChannelData == nullptr) return;

  const int sampleCount = static_cast<int>(converted.frameLength);
  const int16_t* samples = converted.int16ChannelData[0];
  QByteArray pcm(reinterpret_cast<const char*>(samples), sampleCount * static_cast<int>(sizeof(int16_t)));
  const qint64 hostTimeMs = voiceHostTimeMs();
  const float level = rootMeanSquareOfInt16(samples, sampleCount);

  BOOL shouldEmitOnset = NO;
  BOOL shouldEndUtterance = NO;
  int utteranceId = 0;

  @synchronized(self) {
    if (!self.capturing) return;
    const NSTimeInterval now = [NSDate timeIntervalSinceReferenceDate];
    if (level < self.noiseFloor * 1.4f) {
      self.noiseFloor = (self.noiseFloor * 0.95f) + (level * 0.05f);
    }
    const float onsetThreshold =
        std::max(kMinimumOnsetRootMeanSquare, self.noiseFloor * kOnsetAboveNoiseFloor);
    const float silenceThreshold =
        std::max(self.noiseFloor * kSilenceAboveNoiseFloor, onsetThreshold * 0.55f);

    if (level >= onsetThreshold) {
      self.lastSpeechTime = now;
      if (!self.utteranceOpen) {
        self.utteranceOpen = YES;
        self.currentUtteranceId += 1;
        utteranceId = self.currentUtteranceId;
        shouldEmitOnset = YES;
      }
    } else if (self.utteranceOpen) {
      if (level > silenceThreshold) {
        self.lastSpeechTime = now;
      } else if ((now - self.lastSpeechTime) * 1000.0 >= kSilenceMillisecondsToEndUtterance) {
        self.utteranceOpen = NO;
        utteranceId = self.currentUtteranceId;
        shouldEndUtterance = YES;
      }
    }
  }

  AudioPcmFrame frame;
  frame.pcmInt16Mono = pcm;
  frame.sampleRateHz = static_cast<int>(kTranscriptionSampleRateHz);
  frame.hostTimeMs = hostTimeMs;
  [self emitOnMain:^(AppleAudioCapture* capture) {
    emit capture->pcmFrame(frame);
    if (shouldEmitOnset) emit capture->speechOnset(utteranceId, hostTimeMs);
    if (shouldEndUtterance) emit capture->speechEnded(utteranceId);
  }];
}

- (BOOL)startAudioEngine {
  AVAudioInputNode* inputNode = self.audioEngine.inputNode;
  AVAudioFormat* format = [inputNode outputFormatForBus:0];
  if (format == nil || format.sampleRate <= 0 || format.channelCount == 0) {
    return NO;
  }
  if (![self prepareConverterForFormat:format]) return NO;

  __weak AvaAppleAudioCaptureSession* weakSelf = self;
  [inputNode removeTapOnBus:0];
  [inputNode installTapOnBus:0
                  bufferSize:kAudioTapFrameCount
                      format:format
                       block:^(AVAudioPCMBuffer* buffer, AVAudioTime* /*when*/) {
                         AvaAppleAudioCaptureSession* strongSelf = weakSelf;
                         if (strongSelf == nil) return;
                         [strongSelf handleAudioBuffer:buffer];
                       }];
  [self.audioEngine prepare];
  NSError* error = nil;
  const BOOL started = [self.audioEngine startAndReturnError:&error];
  if (!started) {
    [inputNode removeTapOnBus:0];
    return NO;
  }
  return YES;
}

- (void)stopAudioEngine {
  if (self.audioEngine.isRunning) {
    [self.audioEngine stop];
  }
  [self.audioEngine.inputNode removeTapOnBus:0];
  self.converter = nil;
}

- (void)observeConfigurationChanges {
  if (self.configurationObserver != nil) return;
  __weak AvaAppleAudioCaptureSession* weakSelf = self;
  self.configurationObserver = [[NSNotificationCenter defaultCenter]
      addObserverForName:AVAudioEngineConfigurationChangeNotification
                  object:self.audioEngine
                   queue:[NSOperationQueue mainQueue]
              usingBlock:^(NSNotification*) {
                AvaAppleAudioCaptureSession* strongSelf = weakSelf;
                if (strongSelf == nil) return;
                @synchronized(strongSelf) {
                  if (!strongSelf.capturing) return;
                  [strongSelf stopAudioEngine];
                  if (![strongSelf startAudioEngine]) {
                    [strongSelf emitOnMain:^(AppleAudioCapture* capture) {
                      emit capture->captureFailed(SpeechEngineError::MicrophoneFailed);
                    }];
                  }
                }
              }];
}

- (void)stopObservingConfigurationChanges {
  if (self.configurationObserver == nil) return;
  [[NSNotificationCenter defaultCenter] removeObserver:self.configurationObserver];
  self.configurationObserver = nil;
}

@end

class AppleAudioCapture::Private {
public:
  AvaAppleAudioCaptureSession* session = nil;
};

AppleAudioCapture::AppleAudioCapture(QObject* parent)
    : AudioCapture(parent), private_(std::make_unique<Private>()) {
  private_->session = [[AvaAppleAudioCaptureSession alloc] init];
  private_->session.owner = this;
}

AppleAudioCapture::~AppleAudioCapture() {
  if (private_ == nullptr || private_->session == nil) return;
  private_->session.owner = nullptr;
  @synchronized(private_->session) {
    private_->session.capturing = NO;
    private_->session.utteranceOpen = NO;
    [private_->session stopObservingConfigurationChanges];
    [private_->session stopAudioEngine];
  }
  private_->session = nil;
}

bool AppleAudioCapture::isAvailable() const {
  if (private_ == nullptr || private_->session == nil) return false;
  AVAudioFormat* format = [private_->session.audioEngine.inputNode outputFormatForBus:0];
  return format != nil && format.sampleRate > 0 && format.channelCount > 0;
}

bool AppleAudioCapture::isCapturing() const {
  return private_ != nullptr && private_->session.capturing;
}

void AppleAudioCapture::requestPermission() {
  const AVAuthorizationStatus status =
      [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
  QPointer<AppleAudioCapture> guard(this);
  auto finish = [guard](bool granted) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (guard.isNull()) return;
      emit guard->permissionFinished(granted, granted ? SpeechEngineError::None
                                                      : SpeechEngineError::PermissionDenied);
    });
  };

  if (status == AVAuthorizationStatusNotDetermined) {
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                             completionHandler:^(BOOL granted) {
                               finish(granted);
                             }];
    return;
  }
  finish(status == AVAuthorizationStatusAuthorized);
}

void AppleAudioCapture::startCapture() {
  if (private_->session.capturing) return;
  @synchronized(private_->session) {
    if (![private_->session startAudioEngine]) return;
    private_->session.capturing = YES;
    private_->session.utteranceOpen = NO;
    [private_->session observeConfigurationChanges];
  }
}

void AppleAudioCapture::stopCapture() {
  if (private_ == nullptr || private_->session == nil) return;
  const bool wasCapturing = private_->session.capturing;
  @synchronized(private_->session) {
    private_->session.capturing = NO;
    private_->session.utteranceOpen = NO;
    [private_->session stopObservingConfigurationChanges];
    [private_->session stopAudioEngine];
  }
  if (wasCapturing) emit captureStopped();
}
