#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../bridge/bridge_manager.h"

namespace bopcore {

void showSensorBridgeDialog(HWND parent, HINSTANCE hInst, BridgeManager* bridge);
void showDriverHubDialog(HWND parent, HINSTANCE hInst);

} // namespace bopcore

