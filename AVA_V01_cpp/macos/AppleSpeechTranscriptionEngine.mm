#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <Speech/Speech.h>

#include "AppleSpeechTranscriptionEngine.h"

#include <QPointer>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cstring>

namespace {

constexpr NSTimeInterval kRecognitionTaskRotateSeconds = 45.0;
constexpr NSUInteger kMaxPendingAudioFrames = 200;

QString nsStringToQString(NSString* text) {
  if (text == nil) return {};
  return QString::fromUtf8(text.UTF8String);
}

NSString* qStringToNsString(const QString& text) {
  return [NSString stringWithUTF8String:text.toUtf8().constData()];
}

double averageConfidence(SFTranscription* transcription) {
  if (transcription == nil || transcription.segments.count == 0) return 0.0;
  double sum = 0.0;
  int counted = 0;
  for (SFTranscriptionSegment* segment in transcription.segments) {
    // Zero is a real on-device score. Skipping it used to turn a silent or
    // uncertain transcript into "unknown", which the matcher then accepted.
    sum += std::max(0.0, static_cast<double>(segment.confidence));
    ++counted;
  }
  if (counted == 0) return 0.0;
  return sum / static_cast<double>(counted);
}

SFSpeechRecognizer* makeChileanOnDeviceRecognizer() {
  NSLocale* locale = [NSLocale localeWithLocaleIdentifier:@"es-CL"];
  SFSpeechRecognizer* recognizer = [[SFSpeechRecognizer alloc] initWithLocale:locale];
  if (recognizer != nil && recognizer.supportsOnDeviceRecognition) {
    return recognizer;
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

@interface AvaPendingAudioFrame : NSObject
@property(nonatomic, strong) NSData* pcm;
@property(nonatomic, assign) int sampleRateHz;
@end

@implementation AvaPendingAudioFrame
@end

@interface AvaAppleTranscriptionSession : NSObject
@property(nonatomic, assign) AppleSpeechTranscriptionEngine* owner;
@property(nonatomic, strong) SFSpeechRecognizer* recognizer;
@property(nonatomic, strong) SFSpeechAudioBufferRecognitionRequest* request;
@property(nonatomic, strong) SFSpeechRecognitionTask* task;
@property(nonatomic, strong) NSArray<NSString*>* contextualPhrases;
@property(nonatomic, assign) BOOL running;
@property(nonatomic, assign) BOOL utteranceOpen;
@property(nonatomic, assign) BOOL acceptingAudio;
@property(nonatomic, assign) NSInteger sessionSerial;
@property(nonatomic, strong) NSTimer* rotateTimer;
@property(nonatomic, strong) NSMutableArray<AvaPendingAudioFrame*>* pendingFrames;
@end

@implementation AvaAppleTranscriptionSession

- (instancetype)init {
  self = [super init];
  if (self) {
    _contextualPhrases = @[];
    _sessionSerial = 0;
    _pendingFrames = [NSMutableArray array];
  }
  return self;
}

- (void)emitOnMain:(void (^)(AppleSpeechTranscriptionEngine* engine))block {
  AppleSpeechTranscriptionEngine* owner = self.owner;
  if (owner == nullptr || block == nil) return;
  QPointer<AppleSpeechTranscriptionEngine> guard(owner);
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
  self.acceptingAudio = NO;
}

- (void)appendBufferToCurrentRequest:(NSData*)pcm sampleRateHz:(int)sampleRateHz {
  if (pcm.length == 0 || sampleRateHz <= 0 || self.request == nil) return;
  AVAudioFormat* format = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatInt16
                                                          sampleRate:sampleRateHz
                                                            channels:1
                                                         interleaved:NO];
  const AVAudioFrameCount sampleCount =
      static_cast<AVAudioFrameCount>(pcm.length / sizeof(int16_t));
  if (sampleCount == 0) return;
  AVAudioPCMBuffer* buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format
                                                          frameCapacity:sampleCount];
  if (buffer == nil || buffer.int16ChannelData == nullptr) return;
  buffer.frameLength = sampleCount;
  std::memcpy(buffer.int16ChannelData[0], pcm.bytes, static_cast<size_t>(sampleCount) * sizeof(int16_t));
  [self.request appendAudioPCMBuffer:buffer];
}

- (void)flushPendingFrames {
  if (!self.acceptingAudio || self.request == nil) return;
  for (AvaPendingAudioFrame* frame in self.pendingFrames) {
    [self appendBufferToCurrentRequest:frame.pcm sampleRateHz:frame.sampleRateHz];
  }
  [self.pendingFrames removeAllObjects];
}

- (BOOL)beginRecognitionTask {
  [self stopRecognitionTask];
  self.recognizer = makeChileanOnDeviceRecognizer();
  if (self.recognizer == nil || !self.recognizer.supportsOnDeviceRecognition) {
    return NO;
  }

  SFSpeechAudioBufferRecognitionRequest* request = [[SFSpeechAudioBufferRecognitionRequest alloc] init];
  request.shouldReportPartialResults = YES;
  request.requiresOnDeviceRecognition = YES;
  request.taskHint = SFSpeechRecognitionTaskHintConfirmation;
  request.contextualStrings = self.contextualPhrases;
  self.request = request;
  self.acceptingAudio = YES;

  const NSInteger serial = ++self.sessionSerial;
  __weak AvaAppleTranscriptionSession* weakSelf = self;
  self.task = [self.recognizer
      recognitionTaskWithRequest:request
                   resultHandler:^(SFSpeechRecognitionResult* result, NSError* error) {
                     AvaAppleTranscriptionSession* strongSelf = weakSelf;
                     if (strongSelf == nil) return;
                     @synchronized(strongSelf) {
                       if (serial != strongSelf.sessionSerial) return;
                     }
                     if (result != nil) {
                       const QString text = nsStringToQString(result.bestTranscription.formattedString);
                       const double confidence = averageConfidence(result.bestTranscription);
                       const bool isFinal = result.isFinal;
                       [strongSelf emitOnMain:^(AppleSpeechTranscriptionEngine* engine) {
                         if (!isFinal) {
                           emit engine->partialText(text);
                           return;
                         }
                         SpeechRecognition recognition;
                         recognition.text = text;
                         recognition.confidence = confidence;
                         recognition.isFinal = true;
                         emit engine->recognitionFinished(recognition);
                         @synchronized(strongSelf) {
                           strongSelf.utteranceOpen = NO;
                           if (strongSelf.running && ![strongSelf beginRecognitionTask]) {
                             strongSelf.running = NO;
                             [strongSelf stopRotateTimer];
                             emit engine->transcriptionFailed(
                                 SpeechEngineError::Unavailable,
                                 QStringLiteral("could not restart speech recognition"));
                             return;
                           }
                           [strongSelf flushPendingFrames];
                         }
                       }];
                     }
                     if (error != nil && (result == nil || !result.isFinal)) {
                       const bool transient = recognitionErrorIsTransient(error);
                       [strongSelf emitOnMain:^(AppleSpeechTranscriptionEngine* engine) {
                         BOOL utteranceWasOpen = NO;
                         @synchronized(strongSelf) {
                           if (!strongSelf.running) return;
                           utteranceWasOpen = strongSelf.utteranceOpen;
                           strongSelf.utteranceOpen = NO;
                           if (transient) {
                             if (![strongSelf beginRecognitionTask]) {
                               strongSelf.running = NO;
                               [strongSelf stopRotateTimer];
                               emit engine->transcriptionFailed(
                                   SpeechEngineError::Unavailable,
                                   QStringLiteral("could not restart speech recognition"));
                               return;
                             }
                             [strongSelf flushPendingFrames];
                             if (utteranceWasOpen) emit engine->utteranceAbandoned();
                             return;
                           }
                         }
                         emit engine->transcriptionFailed(SpeechEngineError::Unavailable,
                                                          nsStringToQString(error.localizedDescription));
                       }];
                     }
                   }];
  if (self.task == nil) {
    self.acceptingAudio = NO;
    self.request = nil;
    return NO;
  }
  [self flushPendingFrames];
  return YES;
}

- (void)appendFrame:(const AudioPcmFrame&)frame {
  if (frame.pcmInt16Mono.isEmpty() || frame.sampleRateHz <= 0) return;
  @synchronized(self) {
    if (!self.running) return;
    if (!self.acceptingAudio || self.request == nil) {
      // endAudio closes the request, but the final result arrives later. Keep
      // the next utterance instead of appending it to a request that will ignore it.
      AvaPendingAudioFrame* pending = [[AvaPendingAudioFrame alloc] init];
      pending.pcm = [NSData dataWithBytes:frame.pcmInt16Mono.constData()
                                   length:static_cast<NSUInteger>(frame.pcmInt16Mono.size())];
      pending.sampleRateHz = frame.sampleRateHz;
      [self.pendingFrames addObject:pending];
      if (self.pendingFrames.count > kMaxPendingAudioFrames) {
        [self.pendingFrames removeObjectAtIndex:0];
      }
      return;
    }
    NSData* pcm = [NSData dataWithBytes:frame.pcmInt16Mono.constData()
                                 length:static_cast<NSUInteger>(frame.pcmInt16Mono.size())];
    [self appendBufferToCurrentRequest:pcm sampleRateHz:frame.sampleRateHz];
  }
}

- (void)startRotateTimer {
  [self.rotateTimer invalidate];
  __weak AvaAppleTranscriptionSession* weakSelf = self;
  self.rotateTimer =
      [NSTimer scheduledTimerWithTimeInterval:kRecognitionTaskRotateSeconds
                                      repeats:YES
                                        block:^(NSTimer*) {
                                          AvaAppleTranscriptionSession* strongSelf = weakSelf;
                                          if (strongSelf == nil) return;
                                          @synchronized(strongSelf) {
                                            if (!strongSelf.running || strongSelf.utteranceOpen) {
                                              return;
                                            }
                                            if (![strongSelf beginRecognitionTask]) {
                                              strongSelf.running = NO;
                                              [strongSelf stopRotateTimer];
                                              [strongSelf emitOnMain:^(AppleSpeechTranscriptionEngine* engine) {
                                                emit engine->transcriptionFailed(
                                                    SpeechEngineError::Unavailable,
                                                    QStringLiteral("could not restart speech recognition"));
                                              }];
                                            }
                                          }
                                        }];
}

- (void)stopRotateTimer {
  [self.rotateTimer invalidate];
  self.rotateTimer = nil;
}

@end

class AppleSpeechTranscriptionEngine::Private {
public:
  AvaAppleTranscriptionSession* session = nil;
  QStringList contextualPhrases;
};

AppleSpeechTranscriptionEngine::AppleSpeechTranscriptionEngine(QObject* parent)
    : TranscriptionEngine(parent), private_(std::make_unique<Private>()) {
  private_->session = [[AvaAppleTranscriptionSession alloc] init];
  private_->session.owner = this;
}

AppleSpeechTranscriptionEngine::~AppleSpeechTranscriptionEngine() {
  if (private_ == nullptr || private_->session == nil) return;
  private_->session.owner = nullptr;
  @synchronized(private_->session) {
    private_->session.running = NO;
    private_->session.utteranceOpen = NO;
    [private_->session.pendingFrames removeAllObjects];
    [private_->session stopRotateTimer];
    [private_->session stopRecognitionTask];
  }
  private_->session = nil;
}

bool AppleSpeechTranscriptionEngine::isAvailable() const {
  return makeChileanOnDeviceRecognizer() != nil;
}

bool AppleSpeechTranscriptionEngine::isRunning() const {
  return private_ != nullptr && private_->session.running;
}

void AppleSpeechTranscriptionEngine::setContextualPhrases(const QStringList& phrases) {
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

void AppleSpeechTranscriptionEngine::requestPermission() {
  const SFSpeechRecognizerAuthorizationStatus status = [SFSpeechRecognizer authorizationStatus];
  QPointer<AppleSpeechTranscriptionEngine> guard(this);
  auto finish = [guard](SFSpeechRecognizerAuthorizationStatus newStatus) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (guard.isNull()) return;
      if (newStatus != SFSpeechRecognizerAuthorizationStatusAuthorized) {
        emit guard->permissionFinished(false, SpeechEngineError::PermissionDenied);
        return;
      }
      if (!guard->isAvailable()) {
        emit guard->permissionFinished(false, SpeechEngineError::OfflineModelMissing);
        return;
      }
      emit guard->permissionFinished(true, SpeechEngineError::None);
    });
  };

  if (status == SFSpeechRecognizerAuthorizationStatusNotDetermined) {
    [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus newStatus) {
      finish(newStatus);
    }];
    return;
  }
  finish(status);
}

void AppleSpeechTranscriptionEngine::startTranscription() {
  if (private_->session.running) return;
  if (!isAvailable()) return;
  @synchronized(private_->session) {
    [private_->session.pendingFrames removeAllObjects];
    if (![private_->session beginRecognitionTask]) return;
    private_->session.running = YES;
    private_->session.utteranceOpen = NO;
    [private_->session startRotateTimer];
  }
}

void AppleSpeechTranscriptionEngine::stopTranscription() {
  if (private_ == nullptr || private_->session == nil) return;
  const bool wasRunning = private_->session.running;
  @synchronized(private_->session) {
    private_->session.running = NO;
    private_->session.utteranceOpen = NO;
    [private_->session.pendingFrames removeAllObjects];
    [private_->session stopRotateTimer];
    [private_->session stopRecognitionTask];
  }
  if (wasRunning) emit transcriptionStopped();
}

void AppleSpeechTranscriptionEngine::appendAudio(const AudioPcmFrame& frame) {
  if (private_ == nullptr || private_->session == nil) return;
  [private_->session appendFrame:frame];
}

void AppleSpeechTranscriptionEngine::beginUtterance() {
  if (private_ == nullptr || private_->session == nil) return;
  @synchronized(private_->session) {
    private_->session.utteranceOpen = YES;
  }
}

void AppleSpeechTranscriptionEngine::finishUtterance() {
  if (private_ == nullptr || private_->session == nil) return;
  @synchronized(private_->session) {
    if (!private_->session.running || private_->session.request == nil) return;
    private_->session.acceptingAudio = NO;
    [private_->session.request endAudio];
  }
}

void AppleSpeechTranscriptionEngine::refreshAvailability() { emit availabilityChanged(); }
