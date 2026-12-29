#pragma once

#include "CompilerSupport/filesystem.h"

// Read APK assets through SDL and atomically replace the extracted Data directory
// when the generated content identity differs from the last successful extraction.
// destinationRoot must not be the root of Android internal storage, which SDL searches
// before the APK for relative paths (the extracted copy would shadow the packaged one).
void ExtractAndroidAssets(const fs::path& destinationRoot);
