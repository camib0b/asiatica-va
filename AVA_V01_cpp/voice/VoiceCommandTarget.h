#pragma once

#include "../state/EventCatalog.h"
#include "../state/EventLabelOverrides.h"

#include <QString>
#include <QStringList>

/// Actions the dispatcher may take. WorkWindow implements this by calling the
/// same GameControls clicks and VideoPlayer methods the keyboard uses.
class VoiceCommandTarget {
public:
  virtual ~VoiceCommandTarget() = default;

  virtual bool voiceCommandsAreAllowed() const = 0;
  virtual bool taggingSurfaceIsActive() const = 0;
  virtual bool playbackSurfaceIsActive() const = 0;
  virtual bool playbackIsPlaying() const = 0;
  virtual qint64 currentTaggingPositionMs() const = 0;
  virtual qint64 currentHostTimeMs() const = 0;
  virtual void setPendingVoiceMarkMs(qint64 markMs) = 0;
  virtual void clearPendingVoiceMarkMs() = 0;

  virtual EventLabelOverrides::Table labelOverrides() const = 0;
  virtual bool followUpFlowIsOpen() const = 0;
  virtual QStringList visibleFollowUpCanonicalNames() const = 0;

  virtual bool activateMainEvent(EventCatalog::EventId eventId) = 0;
  virtual bool activateFollowUp(const QString& canonicalName) = 0;
  virtual bool activateStartGame() = 0;
  virtual bool activateNextQuarter() = 0;
  virtual bool cancelFollowUpFlow() = 0;

  virtual bool play() = 0;
  virtual bool pause() = 0;
  virtual bool seekSmallBackward() = 0;
  virtual bool seekSmallForward() = 0;
  virtual bool seekBigBackward() = 0;
  virtual bool seekBigForward() = 0;
};
