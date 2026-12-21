#pragma once
#include <QString>

namespace Pictures
{
// Checks of the viewer's side without a screen: reading every kind it can make
// (and the samples in ZIRAH_PICTURES_SAMPLES or /var/tmp/fp-samples), thumbnails,
// the folder list, details and removing the location, lossless turning, rename,
// Trash and Undo, printing's page. Prints PASS/FAIL lines; returns the failures.
int runSelfTest(const QString &dir);
}
