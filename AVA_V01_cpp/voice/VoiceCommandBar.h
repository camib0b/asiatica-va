#pragma once

#include "VoiceCommandController.h"

#include <QElapsedTimer>
#include <QWidget>

class QLabel;
class QToolButton;

/// Mic toggle, listening indicator, and one feedback line for coaches.
class VoiceCommandBar final : public QWidget {
  Q_OBJECT

public:
  explicit VoiceCommandBar(VoiceCommandController* controller, QWidget* parent = nullptr);

  void applyUiStrings();
  void setVideoOpen(bool videoIsOpen);

  QToolButton* microphoneButton() const { return microphoneButton_; }
  QToolButton* settingsButton() const { return settingsButton_; }
  QLabel* feedbackLabel() const { return feedbackLabel_; }
  QWidget* listeningIndicator() const { return listeningIndicator_; }

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void refreshFromController();
  void applyVisualState();

  VoiceCommandController* controller_ = nullptr;
  QToolButton* microphoneButton_ = nullptr;
  QToolButton* settingsButton_ = nullptr;
  QWidget* listeningIndicator_ = nullptr;
  QLabel* statusLabel_ = nullptr;
  QLabel* feedbackLabel_ = nullptr;
  QElapsedTimer microphonePressTimer_;
  bool microphonePressStartedListening_ = false;
  bool ignoreNextMicrophoneClick_ = false;
};
