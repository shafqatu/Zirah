#pragma once
#include <QString>

namespace Cam
{
// zirah-camera --selftest DIR: the code reader and its descriptions, a photo
// (saved with the camera's name and time, no location), a film (WebM, VP9 +
// Opus; AV1 when this FFmpeg has it) from made-up pictures and sound, and
// the films' small pictures. Prints PASS/FAIL lines; exit 0 when all pass.
int runSelfTest(const QString &folder);
}
