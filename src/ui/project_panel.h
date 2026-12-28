#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../bridge/keyboard_matrix.h"
#include "../circuit/circuit_sim.h"
#include "../core/mcu_engine.h"
#include "../core/pin_database.h"
#include "../core/project_manager.h"

namespace bopcore {

struct ProjectDialogResult {
    bool projectModified = false;
    bool loadedNewProject = false;
    bool datasheetUpdated = false;
    bool rebuildRequested = false;
};

ProjectDialogResult showProjectManagerDialog(HWND parent,
                                             HINSTANCE hInst,
                                             BopProject* project,
                                             CircuitSimulator* circuitSim,
                                             KeyboardMatrix* matrix,
                                             IMcuEngine* engine);

} // namespace bopcore

