#pragma once

/// Typed readiness and failure reasons shared by capture and transcription.
/// Controllers map these to coach-facing messages. Engines do not invent UI text.
enum class SpeechEngineError {
  None = 0,
  PermissionDenied,
  OfflineModelMissing,
  Unavailable,
  MicrophoneFailed,
};
