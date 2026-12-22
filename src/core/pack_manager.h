#pragma once
#include "catalog.h"
#include <string>

namespace bopcore {

struct PackResult {
    bool ok = false;
    bool svdDownloaded = false;
    std::string packDir;
    std::string configPath;
    std::string templatePath;
    std::string svdPath;
    std::string sha256;
    std::string message;
};

class PackManager {
public:
    static std::string cacheRootDir();
    static std::string packDirFor(const std::string& mcuId);
    static bool isCached(const std::string& mcuId);
    static std::string sha256Hex(const std::string& data);

    // Creates local config JSON + starter template, and fetches upstream SVD when URL is present.
    static PackResult downloadPack(const McuEntry& mcu, bool fetchSvd = true);
};

} // namespace bopcore

