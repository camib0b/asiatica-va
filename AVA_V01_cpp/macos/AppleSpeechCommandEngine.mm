#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <Speech/Speech.h>

#include "AppleSpeechCommandEngine.h"

#include "../voice/VoiceHostClock.h"

#include <QDesktopServices>
#include <QMetaObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace {

constexpr float kMinimumOnsetRootMeanSquare = 0.012f;
constexpr float kOnsetAboveNoiseFloor = 3.0f;
constexpr float kSilenceAboveNoiseFloor = 1.6f;
constexpr int kSilenceMillisecondsToEndUtterance = 700;
constexpr int kAudioTapFrameCount = 1024;
constexpr NSTimeInterval kRecognitionTaskRotateSeconds = 45.0;

QString nsStringToQString(NSString* text) {
  if (text == nil) return {};
  return QString::fromUtf8(text.UTF8String);
}

NSString* qStringToNsString(const QString& text) {
  return [NSString stringWithUTF8String:text.toUtf8().constData()];
}

float rootMeanSquareOfBuffer(AVAudioPCMBuffer* buffer) {
  if (buffer == nil || buffer.frameLength == 0) return 0.0f;
  const AVAudioChannelCount channelCount = buffer.format.channelCount;
  if (channelCount == 0) return 0.0f;

  double sumSquares = 0.0;
  int sampleCount = 0;
  if (buffer.floatChannelData != nullptr) {
    for (AVAudioChannelCount channel = 0; channel < channelCount; ++channel) {
      const float* samples = buffer.floatChannelData[channel];
      if (samples == nullptr) continue;
      for (AVAudioFrameCount frame = 0; frame < buffer.frameLength; ++frame) {
        const float sample = samples[frame];
        sumSquares += static_cast<double>(sample) * static_cast<double>(sample);
        ++sampleCount;
      }
    }
  } else if (buffer.int16ChannelData != nullptr) {
    for (AVAudioChannelCount channel = 0; channel < channelCount; ++channel) {
      const int16_t* samples = buffer.int16ChannelData[channel];
      if (samples == nullptr) continue;
      for (AVAudioFrameCount frame = 0; frame < buffer.frameLength; ++frame) {
        const float sample = static_cast<float>(samples[frame]) / 32768.0f;
        sumSquares += static_cast<double>(sample) * static_cast<double>(sample);
        ++sampleCount;
      }
    }
  }
  if (sampleCount == 0) return 0.0f;
  return static_cast<float>(std::sqrt(sumSquares / static_cast<double>(sampleCount)));
}

double averageConfidence(SFTranscription* transcription) {
  if (transcription == nil || transcription.segments.count == 0) return -1.0;
  double sum = 0.0;
  int counted = 0;
  for (SFTranscriptionSegment* segment in transcription.segments) {
    if (segment.confidence <= 0.0f) continue;
    sum += segment.confidence;
    ++counted;
  }
  if (counted == 0) return -1.0;
  return sum / static_cast<double>(counted);
}

SFSpeechRecognizer* makeOnDeviceRecognizer(AppLocale::Language language) {
  NSArray<NSString*>* identifiers = language == AppLocale::Language::Spanish
                                        ? @[ @"es-CL", @"es-MX", @"es-ES", @"es-US", @"es" ]
                                        : @[ @"en-US", @"en-GB", @"en-AU", @"en" ];
  for (NSString* identifier in identifiers) {
    NSLocale* locale = [NSLocale localeWithLocaleIdentifier:identifier];
    SFSpeechRecognizer* recognizer = [[SFSpeechRecognizer alloc] initWithLocale:locale];
    if (recognizer != nil && recognizer.supportsOnDeviceRecognition) {
      return recognizer;
    }
  }
  return nil;
}

bool recognitionErrorIsTransient(NSError* error) {
  if (error == nil) return false;
  // Apple ends a recognition task after silence or about one minute. Those
  // endings are normal during a long tagging session and must restart.
  if ([error.domain isEqualToString:@"kAFAssistantErrorDomain"] &&
      (error.code == 1110 || error.code == 1101 || error.code == 203 || error.code == 216)) {
    return true;
  }
  if ([error.domain isEqualToString:@"kLSRErrorDomain"]) return true;
  return error.code == 301;
}

}  // namespace

@interface AvaAppleSpeechSession : NSObject
@property(nonatomic, assign) AppleSpeechCommandEngine* owner;
@property(nonatomic, strong) AVAudioEngine* audioEngine;
@property(nonatomic, strong) SFSpeechRecognizer* recognizer;
@property(nonatomic, strong) SFSpeechAudioBufferRecognitionRequest* request;
@property(nonatomic, strong) SFSpeechRecognitionTask* task;
@property(nonatomic, strong) NSArray<NSString*>* contextualPhrases;
@property(nonatomic, assign) AppLocale::Language language;
@property(nonatomic, assign) BOOL listening;
@property(nonatomic, assign) BOOL utteranceOpen;
@property(nonatomic, assign) NSTimeInterval lastSpeechTime;
@property(nonatomic, assign) NSTimeInterval taskStartedAt;
@property(nonatomic, assign) NSInteger sessionSerial;
@property(nonatomic, assign) int currentUtteranceId;
@property(nonatomic, assign) int utteranceIdAwaitingFinal;
@property(nonatomic, assign) float noiseFloor;
@property(nonatomic, strong) NSTimer* rotateTimer;
@property(nonatomic, strong) id configurationObserver;
@end

@implementation AvaAppleSpeechSession

- (instancetype)init {
  self = [super init];
  if (self) {
    _audioEngine = [[AVAudioEngine alloc] init];
    _language = AppLocale::Language::Spanish;
    _contextualPhrases = @[];
    _sessionSerial = 0;
    _currentUtteranceId = 0;
    _noiseFloor = 0.004f;
  }
  return self;
}

- (void)emitOnMain:(void (^)(AppleSpeechCommandEngine* engine))block {
  AppleSpeechCommandEngine* owner = self.owner;
  if (owner == nullptr || block == nil) return;
  QPointer<AppleSpeechCommandEngine> guard(owner);
  dispatch_async(dispatch_get_main_queue(), ^{
    if (guard.isNull()) return;
    block(guard.data());
  });
}

- (void)stopRecognitionTask {
  [self.request endAudio];
  [self.task cancel];
  self.task = nil;
  self.request = nil;
}

- (BOOL)beginRecognitionTask {
  [self stopRecognitionTask];
  self.recognizer = makeOnDeviceRecognizer(self.language);
  if (self.recognizer == nil || !self.recognizer.supportsOnDeviceRecognition) {
    return NO;
  }

  SFSpeechAudioBufferRecognitionRequest* request = [[SFSpeechAudioBufferRecognitionRequest alloc] init];
  request.shouldReportPartialResults = YES;
  request.requiresOnDeviceRecognition = YES;
  request.taskHint = SFSpeechRecognitionTaskHintConfirmation;
  request.contextualStrings = self.contextualPhrases;
  self.request = request;
  self.taskStartedAt = [NSDate timeIntervalSinceReferenceDate];

  const NSInteger serial = ++self.sessionSerial;
  __weak AvaAppleSpeechSession* weakSelf = self;
  self.task = [self.recognizer
      recognitionTaskWithRequest:request
                   resultHandler:^(SFSpeechRecognitionResult* result, NSError* error) {
                     AvaAppleSpeechSession* strongSelf = weakSelf;
                     if (strongSelf == nil) return;
                     @synchronized(strongSelf) {
                       if (serial != strongSelf.sessionSerial) return;
                     }
                     if (result != nil) {
                       const QString text = nsStringToQString(result.bestTranscription.formattedString);
                       const double confidence = averageConfidence(result.bestTranscription);
                       const bool isFinal = result.isFinal;
                       int utteranceId = 0;
                       @synchronized(strongSelf) {
                         utteranceId = strongSelf.utteranceIdAwaitingFinal > 0
                                           ? strongSelf.utteranceIdAwaitingFinal
                                           : strongSelf.currentUtteranceId;
                       }
                       [strongSelf emitOnMain:^(AppleSpeechCommandEngine* engine) {
                         if (!isFinal) {
                           emit engine->partialText(utteranceId, text);
                           return;
                         }
                         SpeechRecognition recognition;
                         recognition.text = text;
                         recognition.confidence = confidence;
                         recognition.isFinal = true;
                         emit engine->recognitionFinished(utteranceId, recognition);
                         @synchronized(strongSelf) {
                           strongSelf.utteranceIdAwaitingFinal = 0;
                           if (strongSelf.listening) {
                             [strongSelf beginRecognitionTask];
                           }
                         }
                       }];
                     }
                     if (error != nil && (result == nil || !result.isFinal)) {
                       const bool transient = recognitionErrorIsTransient(error);
                       [strongSelf emitOnMain:^(AppleSpeechCommandEngine* engine) {
                         @synchronized(strongSelf) {
                           if (!strongSelf.listening) return;
                           if (transient) {
                             [strongSelf beginRecognitionTask];
                             return;
                           }
                         }
                         emit engine->listeningFailed(nsStringToQString(error.localizedDescription));
                       }];
                     }
                   }];
  return self.task != nil;
}

- (void)handleAudioBuffer:(AVAudioPCMBuffer*)buffer {
  SFSpeechAudioBufferRecognitionRequest* request = nil;
  BOOL shouldEmitOnset = NO;
  BOOL shouldEndUtterance = NO;
  int utteranceId = 0;
  const qint64 hostTimeMs = voiceHostTimeMs();

  @synchronized(self) {
    if (!self.listening || self.request == nil) return;
    request = self.request;
    [request appendAudioPCMBuffer:buffer];

    const float level = rootMeanSquareOfBuffer(buffer);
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
        if (self.utteranceIdAwaitingFinal == 0) {
          self.utteranceIdAwaitingFinal = utteranceId;
        }
        shouldEmitOnset = YES;
      }
    } else if (self.utteranceOpen) {
      if (level > silenceThreshold) {
        self.lastSpeechTime = now;
      } else if ((now - self.lastSpeechTime) * 1000.0 >= kSilenceMillisecondsToEndUtterance) {
        self.utteranceOpen = NO;
        shouldEndUtterance = YES;
      }
    }
  }

  if (shouldEmitOnset) {
    [self emitOnMain:^(AppleSpeechCommandEngine* engine) {
      emit engine->speechOnset(utteranceId, hostTimeMs);
    }];
  }
  if (shouldEndUtterance) {
    @synchronized(self) {
      [self.request endAudio];
    }
  }
}

- (BOOL)startAudioEngine {
  AVAudioInputNode* inputNode = self.audioEngine.inputNode;
  AVAudioFormat* format = [inputNode outputFormatForBus:0];
  if (format == nil || format.sampleRate <= 0 || format.channelCount == 0) {
    return NO;
  }

  __weak AvaAppleSpeechSession* weakSelf = self;
  [inputNode removeTapOnBus:0];
  [inputNode installTapOnBus:0
                  bufferSize:kAudioTapFrameCount
                      format:format
                       block:^(AVAudioPCMBuffer* buffer, AVAudioTime* /*when*/) {
                         AvaAppleSpeechSession* strongSelf = weakSelf;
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
}

- (void)startRotateTimer {
  [self.rotateTimer invalidate];
  __weak AvaAppleSpeechSession* weakSelf = self;
  self.rotateTimer =
      [NSTimer scheduledTimerWithTimeInterval:kRecognitionTaskRotateSeconds
                                      repeats:YES
                                        block:^(NSTimer*) {
                                          AvaAppleSpeechSession* strongSelf = weakSelf;
                                          if (strongSelf == nil) return;
                                          @synchronized(strongSelf) {
                                            if (!strongSelf.listening || strongSelf.utteranceOpen) {
                                              return;
                                            }
                                            [strongSelf beginRecognitionTask];
                                          }
                                        }];
}

- (void)stopRotateTimer {
  [self.rotateTimer invalidate];
  self.rotateTimer = nil;
}

- (void)observeConfigurationChanges {
  if (self.configurationObserver != nil) return;
  __weak AvaAppleSpeechSession* weakSelf = self;
  self.configurationObserver = [[NSNotificationCenter defaultCenter]
      addObserverForName:AVAudioEngineConfigurationChangeNotification
                  object:self.audioEngine
                   queue:[NSOperationQueue mainQueue]
              usingBlock:^(NSNotification*) {
                AvaAppleSpeechSession* strongSelf = weakSelf;
                if (strongSelf == nil) return;
                @synchronized(strongSelf) {
                  if (!strongSelf.listening) return;
                  [strongSelf stopAudioEngine];
                  if (![strongSelf startAudioEngine]) {
                    [strongSelf emitOnMain:^(AppleSpeechCommandEngine* engine) {
                      emit engine->listeningFailed(QStringLiteral("could not restart the microphone"));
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

class AppleSpeechCommandEngine::Private {
public:
  AvaAppleSpeechSession* session = nil;
  QStringList contextualPhrases;
  AppLocale::Language language = AppLocale::Language::Spanish;
};

AppleSpeechCommandEngine::AppleSpeechCommandEngine(QObject* parent)
    : SpeechCommandEngine(parent), private_(std::make_unique<Private>()) {
  private_->session = [[AvaAppleSpeechSession alloc] init];
  private_->session.owner = this;
}

AppleSpeechCommandEngine::~AppleSpeechCommandEngine() {
  if (private_ == nullptr || private_->session == nil) return;
  private_->session.owner = nullptr;
  @synchronized(private_->session) {
    private_->session.listening = NO;
    private_->session.utteranceOpen = NO;
    private_->session.utteranceIdAwaitingFinal = 0;
    [private_->session stopRotateTimer];
    [private_->session stopObservingConfigurationChanges];
    [private_->session stopAudioEngine];
    [private_->session stopRecognitionTask];
  }
  private_->session = nil;
}

bool AppleSpeechCommandEngine::isAvailable() const {
  return private_ != nullptr && makeOnDeviceRecognizer(private_->language) != nil;
}

bool AppleSpeechCommandEngine::isListening() const {
  return private_ != nullptr && private_->session.listening;
}

void AppleSpeechCommandEngine::setContextualPhrases(const QStringList& phrases) {
  private_->contextualPhrases = phrases;
  NSMutableArray<NSString*>* converted = [NSMutableArray array];
  const int limit = std::min(static_cast<int>(phrases.size()), 100);
  for (int index = 0; index < limit; ++index) {
    [converted addObject:qStringToNsString(phrases.at(index))];
  }
  @synchronized(private_->session) {
    private_->session.contextualPhrases = converted;
  }
}

void AppleSpeechCommandEngine::setRecognitionLanguage(AppLocale::Language language) {
  const bool changed = private_->language != language;
  private_->language = language;
  private_->session.language = language;
  if (changed) emit availabilityChanged();
}

void AppleSpeechCommandEngine::requestPermissions() {
  const SFSpeechRecognizerAuthorizationStatus speechStatus =
      [SFSpeechRecognizer authorizationStatus];
  const AVAuthorizationStatus microphoneStatus =
      [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];

  QPointer<AppleSpeechCommandEngine> guard(this);
  auto finishIfReady = [guard](SFSpeechRecognizerAuthorizationStatus speech,
                               AVAuthorizationStatus microphone) {
    const bool granted = speech == SFSpeechRecognizerAuthorizationStatusAuthorized &&
                         microphone == AVAuthorizationStatusAuthorized;
    QString message;
    if (!granted) message = QStringLiteral("denied");
    dispatch_async(dispatch_get_main_queue(), ^{
      if (guard.isNull()) return;
      if (granted && !guard->isAvailable()) {
        emit guard->permissionFinished(false, QStringLiteral("offline-model-missing"));
        return;
      }
      emit guard->permissionFinished(granted, message);
    });
  };

  if (speechStatus == SFSpeechRecognizerAuthorizationStatusNotDetermined) {
    [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus newSpeechStatus) {
      if (microphoneStatus == AVAuthorizationStatusNotDetermined) {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                 completionHandler:^(BOOL granted) {
                                   finishIfReady(newSpeechStatus, granted ? AVAuthorizationStatusAuthorized
                                                                           : AVAuthorizationStatusDenied);
                                 }];
        return;
      }
      finishIfReady(newSpeechStatus, microphoneStatus);
    }];
    return;
  }

  if (microphoneStatus == AVAuthorizationStatusNotDetermined) {
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                             completionHandler:^(BOOL granted) {
                               finishIfReady(speechStatus, granted ? AVAuthorizationStatusAuthorized
                                                                   : AVAuthorizationStatusDenied);
                             }];
    return;
  }

  finishIfReady(speechStatus, microphoneStatus);
}

void AppleSpeechCommandEngine::startListening() {
  if (private_->session.listening) return;
  if (!isAvailable()) {
    emit listeningFailed(QStringLiteral("offline-model-missing"));
    return;
  }
  private_->session.language = private_->language;
  @synchronized(private_->session) {
    if (![private_->session beginRecognitionTask]) {
      emit listeningFailed(QStringLiteral("could not start on-device recognition"));
      return;
    }
    if (![private_->session startAudioEngine]) {
      [private_->session stopRecognitionTask];
      emit listeningFailed(QStringLiteral("could not start the microphone"));
      return;
    }
    private_->session.listening = YES;
    private_->session.utteranceOpen = NO;
    [private_->session observeConfigurationChanges];
    [private_->session startRotateTimer];
  }
}

void AppleSpeechCommandEngine::stopListening() {
  if (private_ == nullptr || private_->session == nil) return;
  const bool wasListening = private_->session.listening;
  @synchronized(private_->session) {
    private_->session.listening = NO;
    private_->session.utteranceOpen = NO;
    private_->session.utteranceIdAwaitingFinal = 0;
    [private_->session stopRotateTimer];
    [private_->session stopObservingConfigurationChanges];
    [private_->session stopAudioEngine];
    [private_->session stopRecognitionTask];
  }
  if (wasListening) emit listeningStopped();
}

void AppleSpeechCommandEngine::openPrivacySettings() {
  const bool speechDenied =
      [SFSpeechRecognizer authorizationStatus] != SFSpeechRecognizerAuthorizationStatusAuthorized;
  const QString pane = speechDenied ? QStringLiteral("Privacy_SpeechRecognition")
                                    : QStringLiteral("Privacy_Microphone");
  const QUrl legacySettings(
      QStringLiteral("x-apple.systempreferences:com.apple.preference.security?") + pane);
  if (!QDesktopServices::openUrl(legacySettings)) {
    QDesktopServices::openUrl(QUrl(
        QStringLiteral("x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension?") +
        pane));
  }
}
