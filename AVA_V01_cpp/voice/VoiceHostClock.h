#pragma once

#include <QtGlobal>

/// Monotonic host clock shared by speech onset and the video-position samples.
/// Wall-clock time can jump; this clock only moves forward.
qint64 voiceHostTimeMs();
