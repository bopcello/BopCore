#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include "../core/catalog.h"

namespace bopcore {

struct LibrarySelection {
    bool accepted = false;
    bool loadTemplate = false;
    std::string mcuId;
    std::string templateCode;
    std::string templateExt;
    std::string langHint; // "asm", "c", "ino", "py", "rs", "spin", "xml", "json", "makefile", "text"
};

// Opens the modal BopCore MCU Library Explorer & Pack Downloader dialog.
LibrarySelection showLibraryExplorerDialog(HWND parent, HINSTANCE hInst, const std::string& activeMcuId,
                                           const char* dialogTitle = nullptr,
                                           const char* acceptBtnText = nullptr);

} // namespace bopcore

