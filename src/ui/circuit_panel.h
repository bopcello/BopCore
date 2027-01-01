#pragma once
#define WIN32_LEAN_AND_MEAN
#include "../bridge/bridge_manager.h"
#include "../bridge/keyboard_matrix.h"
#include "../circuit/circuit_sim.h"
#include "../circuit/ngspice_backend.h"
#include "../core/mcu_engine.h"
#include "../core/project_manager.h"
#include <vector>
#include <windows.h>

namespace bopcore {

void showCircuitStudioDialog(HWND parent, HINSTANCE hInst,
                             CircuitSimulator *sim, IMcuEngine *engine,
                             BridgeManager *bridge,
                             BopProject *project = nullptr,
                             NgspiceBackend *ngspice = nullptr,
                             KeyboardMatrix *matrix = nullptr,
                             const std::vector<IMcuEngine *> &extraEngines = {});

HWND createCircuitStudioChild(HWND parent, HINSTANCE hInst,
                              CircuitSimulator *sim, IMcuEngine *engine,
                              BridgeManager *bridge,
                              BopProject *project = nullptr,
                              NgspiceBackend *ngspice = nullptr,
                              KeyboardMatrix *matrix = nullptr,
                              const std::vector<IMcuEngine *> &extraEngines = {});
void tickCircuitStudioChild(HWND hwnd, double dtSeconds);
void syncCircuitStudioEngines(HWND hwnd, IMcuEngine *engine,
                              const std::vector<IMcuEngine *> &extraEngines = {});
void destroyCircuitStudioChild(HWND hwnd);

} // namespace bopcore
