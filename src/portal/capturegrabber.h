#pragma once
// Frames from the zirah-capture plugin, through its client library.
#include "grabber.h"

namespace portal
{
/** Makes a capture client in the calling thread (see grabber.h). */
std::unique_ptr<Grabber> makeCaptureGrabber();
}
