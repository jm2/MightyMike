#pragma once

#include "CompilerSupport/filesystem.h"

#include <functional>
#include <string>

// Reads a packaged file ("Data/...") and returns its bytes, or throws if it is missing.
using PackagedAssetReader = std::function<std::string(const char* relativePath)>;

// Where to extract, given SDL_GetPrefPath(). On Android that is internal storage, which SDL
// searches before the APK for relative paths: extracting into <internal>/Data would make the
// old extracted copy shadow the APK after an app update. So extract one level down.
fs::path AndroidAssetExtractionRoot(const fs::path& prefPath);

// Read APK assets through SDL and atomically replace the extracted Data directory
// when the generated content identity differs from the last successful extraction.
// destinationRoot must come from AndroidAssetExtractionRoot().
void ExtractAndroidAssets(const fs::path& destinationRoot);

// Same, reading packaged files through readPackaged (the content identity, the file list
// and every asset). The installed marker is still read from the filesystem.
void ExtractAndroidAssets(const fs::path& destinationRoot, const PackagedAssetReader& readPackaged);
