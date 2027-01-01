#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../bridge/bridge_manager.h"
#include "../circuit/circuit_sim.h"

namespace bopcore {

void showSensorBridgeDialog(HWND parent, HINSTANCE hInst, BridgeManager* bridge);
void showDriverHubDialog(HWND parent, HINSTANCE hInst);

HWND createSensorPanelChild(HWND parent, HINSTANCE hInst,
                            BridgeManager* bridge, CircuitSimulator* sim);
void tickSensorPanelChild(HWND hwnd, double dtSeconds);
void refreshSensorPanelFromCircuit(HWND hwnd);
void setSensorPanelFont(HWND hwnd, HFONT uiFont, HFONT monoFont);
void destroySensorPanelChild(HWND hwnd);

} // namespace bopcore

