#include "assetextract.h"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

static void Check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

static void Write(const fs::path& path, const std::string& bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream file(path.c_str(), std::ios::binary);
    file << bytes;
    Check(file.good(), "fixture write failed");
}

static std::string Read(const fs::path& path)
{
    std::ifstream file(path.c_str(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// SDL on Android resolves a relative path against internal storage before the APK.
static std::string ReadLikeAndroidSDL(const fs::path& internal, const fs::path& apk, const char* relativePath)
{
    for (const fs::path& root : {internal, apk})
        if (fs::is_regular_file(root / relativePath))
            return Read(root / relativePath);
    throw std::runtime_error(std::string("Couldn't read asset: ") + relativePath);
}

// Install an APK, extract its assets, update the APK, extract again, and return the bytes
// of the extracted asset after the update.
static std::string ExtractAcrossAppUpdate(const fs::path& internal, const fs::path& extractionRoot)
{
    const fs::path apk = internal.parent_path() / (internal.filename().string() + "-apk");
    const PackagedAssetReader reader = [&](const char* relativePath) {
        return ReadLikeAndroidSDL(internal, apk, relativePath);
    };
    Write(apk / "Data/System/gamecontrollerdb.txt", "controllers");
    Write(apk / "Data/files.txt", "Data/System/gamecontrollerdb.txt\nData/asset.bin\n");
    Write(apk / "Data/asset.bin", "v1");
    Write(apk / "Data/content.sha256", std::string(64, 'd'));
    ExtractAndroidAssets(extractionRoot, reader);
    Check(Read(extractionRoot / "Data/asset.bin") == "v1", "first install extraction failed");
    Write(apk / "Data/asset.bin", "v2");
    Write(apk / "Data/content.sha256", std::string(64, 'e'));
    ExtractAndroidAssets(extractionRoot, reader);
    Check(Read(extractionRoot / "Data/.asset-content") == std::string(64, 'e'), "update not marked current");
    return Read(extractionRoot / "Data/asset.bin");
}

int main(int argc, char** argv)
{
    try
    {
        Check(argc == 2, "scratch directory required");
        fs::current_path(argv[1]);
        const auto destination = fs::current_path() / "installed";
        Write("Data/System/gamecontrollerdb.txt", "controllers");
        Write("Data/asset.bin", "old bytes");
        Write("Data/files.txt", "Data/System/gamecontrollerdb.txt\nData/asset.bin\n");
        Write("Data/content.sha256", std::string(64, 'a'));
        ExtractAndroidAssets(destination);
        Check(Read(destination / "Data/asset.bin") == "old bytes", "initial extraction failed");
        Write(destination / "Data/retained", "same content ID");
        ExtractAndroidAssets(destination);
        Check(fs::exists(destination / "Data/retained"), "same-content launch unnecessarily extracted");

        // A damaged installed marker must be repaired even without an APK update.
        fs::remove(destination / "Data/.asset-content");
        fs::create_directory(destination / "Data/.asset-content");
        Write(destination / "Data/asset.bin", "damaged bytes");
        ExtractAndroidAssets(destination);
        Check(Read(destination / "Data/asset.bin") == "old bytes", "unreadable marker prevented repair");
        Check(Read(destination / "Data/.asset-content") == std::string(64, 'a'), "marker was not repaired");

        // Marketing version never changes: only the packaged bytes/content ID do.
        Write("Data/asset.bin", "new bytes");
        Write("Data/content.sha256", std::string(64, 'b'));
        fs::remove("Data/System/gamecontrollerdb.txt");
        bool failed = false;
        try { ExtractAndroidAssets(destination); } catch (const std::exception&) { failed = true; }
        Check(failed, "incomplete extraction unexpectedly succeeded");
        Check(Read(destination / "Data/asset.bin") == "old bytes", "failure lost old installation");
        Check(Read(destination / "Data/.asset-content") == std::string(64, 'a'), "failure marked new assets current");
        Write("Data/System/gamecontrollerdb.txt", "controllers");
        ExtractAndroidAssets(destination);
        Check(Read(destination / "Data/asset.bin") == "new bytes", "same-version update left stale bytes");
        Check(!fs::exists(destination / "Data/retained"), "update retained deleted assets");

        fs::rename(destination / "Data", destination / "Data.old");
        ExtractAndroidAssets(destination);
        Check(Read(destination / "Data/asset.bin") == "new bytes", "interrupted swap not recovered");

        Write(destination / "Data.old/asset.bin", "stale backup");
        Write(destination / "Data.new/asset.bin", "abandoned staging");
        ExtractAndroidAssets(destination);
        Check(!fs::exists(destination / "Data.old"), "completed swap retained old backup");
        Check(!fs::exists(destination / "Data.new"), "current assets retained abandoned staging");

        Write("Data/content.sha256", std::string(64, 'c'));
        Write("Data/files.txt", "Data/../../outside\n");
        failed = false;
        try { ExtractAndroidAssets(destination); } catch (const std::exception&) { failed = true; }
        Check(failed, "unsafe manifest accepted");
        Check(Read(destination / "Data/asset.bin") == "new bytes", "unsafe manifest lost installed data");

        // An app update must replace the extracted assets even though SDL prefers internal
        // storage over the APK. Control: extracting into the root of internal storage lets the
        // old extracted copy shadow the new APK, which proves the model reproduces the bug.
        const fs::path internal = fs::current_path() / "internal";
        Check(ExtractAcrossAppUpdate(internal, AndroidAssetExtractionRoot(internal)) == "v2",
            "app update kept stale extracted assets");
        Check(!fs::exists(internal / "Data"), "extraction wrote where SDL looks before the APK");
        const fs::path shadowed = fs::current_path() / "shadowed";
        Check(ExtractAcrossAppUpdate(shadowed, shadowed) == "v1", "model does not reproduce shadowing");

        std::cout << "Asset extraction tests passed.\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
