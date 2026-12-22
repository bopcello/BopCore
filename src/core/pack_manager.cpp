#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shlobj.h>

#include "pack_manager.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

namespace bopcore {

namespace {

void ensureDirRecursive(const std::string& path) {
    if (path.empty()) return;
    DWORD attrs = GetFileAttributesA(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        return;
    }
    size_t pos = path.find_last_of("\\/");
    if (pos != std::string::npos && pos > 2) {
        ensureDirRecursive(path.substr(0, pos));
    }
    CreateDirectoryA(path.c_str(), nullptr);
}

bool writeTextFile(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return out.good();
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

bool httpGetHttps(const std::string& url, std::string& outBody, std::string& outErr) {
    std::wstring wurl = utf8ToWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        outErr = "Invalid URL format.";
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"BopCore/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        outErr = "WinHttpOpen failed.";
        return false;
    }
    WinHttpSetTimeouts(hSession, 5000, 5000, 10000, 15000);

    HINTERNET hConn = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (!hConn) {
        WinHttpCloseHandle(hSession);
        outErr = "Connection failed.";
        return false;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", pathBuf, nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) {
        WinHttpCloseHandle(hConn);
        WinHttpCloseHandle(hSession);
        outErr = "OpenRequest failed.";
        return false;
    }

    bool ok = false;
    if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
        if (status == 200) {
            outBody.clear();
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                std::vector<char> buf(avail);
                DWORD read = 0;
                if (!WinHttpReadData(hReq, buf.data(), avail, &read)) break;
                outBody.append(buf.data(), read);
                if (outBody.size() > 32 * 1024 * 1024) break; // safety cap 32 MB
            }
            ok = !outBody.empty();
        } else {
            std::ostringstream ss;
            ss << "HTTP " << status;
            outErr = ss.str();
        }
    } else {
        outErr = "Offline or request timed out.";
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSession);
    return ok;
}

} // namespace

std::string PackManager::cacheRootDir() {
    char buf[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) {
        return std::string(buf) + "\\bopcello\\BopCore\\packs";
    }
    return "packs";
}

std::string PackManager::packDirFor(const std::string& mcuId) {
    return cacheRootDir() + "\\" + mcuId;
}

bool PackManager::isCached(const std::string& mcuId) {
    std::string cfg = packDirFor(mcuId) + "\\device.json";
    DWORD attrs = GetFileAttributesA(cfg.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::string PackManager::sha256Hex(const std::string& data) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) == 0) {
            BCryptHashData(hHash, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),
                           static_cast<ULONG>(data.size()), 0);
            unsigned char digest[32]{};
            if (BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0) {
                char tmp[65]{};
                for (int i = 0; i < 32; ++i) {
                    std::snprintf(tmp + i * 2, 3, "%02x", digest[i]);
                }
                hex = tmp;
            }
            BCryptDestroyHash(hHash);
        }
        BCryptCloseAlgorithmProvider(hAlg, 0);
    }
    return hex;
}

PackResult PackManager::downloadPack(const McuEntry& mcu, bool fetchSvd) {
    PackResult res;
    res.packDir = packDirFor(mcu.id);
    ensureDirRecursive(res.packDir);

    res.configPath = res.packDir + "\\device.json";
    std::string cfg = McuCatalog::generateConfigJson(mcu);
    if (!writeTextFile(res.configPath, cfg)) {
        res.message = "Failed to write device.json to cache.";
        return res;
    }

    res.templatePath = res.packDir + "\\main" + mcu.starterExt;
    std::string tmpl = McuCatalog::generateStarterTemplate(mcu);
    writeTextFile(res.templatePath, tmpl);
    res.sha256 = sha256Hex(cfg);

    if (fetchSvd && !mcu.svdOrConfigUrl.empty()) {
        std::string body, err;
        if (httpGetHttps(mcu.svdOrConfigUrl, body, err)) {
            res.svdPath = res.packDir + "\\" + mcu.id + ".svd";
            if (writeTextFile(res.svdPath, body)) {
                res.svdDownloaded = true;
                res.sha256 = sha256Hex(body);
                res.message = "Downloaded config, template & SVD (" +
                              std::to_string(body.size() / 1024) + " KB).";
            }
        } else {
            res.message = "Saved config & starter template (SVD fetch skipped: " + err + ").";
        }
    } else {
        res.message = "Saved device config & starter template locally.";
    }

    res.ok = true;
    return res;
}

} // namespace bopcore

