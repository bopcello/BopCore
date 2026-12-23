#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../bridge/bridge_manager.h"
#include "../circuit/circuit_sim.h"
#include "../core/mcu_engine.h"

namespace bopcore {

void showCircuitStudioDialog(HWND parent, HINSTANCE hInst, CircuitSimulator* sim,
                             IMcuEngine* engine, BridgeManager* bridge);

} // namespace bopcore

