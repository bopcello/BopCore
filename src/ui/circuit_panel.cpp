#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <d3d11.h>

#include "../circuit/circuit_importer.h"
#include "../core/pin_database.h"
#include "../core/pin_router.h"
#include "circuit_panel.h"

#include "../../third_party/imgui-node-editor/imgui_node_editor.h"
#include "../../third_party/imgui/imgui.h"
#include "../../third_party/imgui/imgui_impl_dx11.h"
#include "../../third_party/imgui/imgui_impl_win32.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd,
                                                             UINT msg,
                                                             WPARAM wParam,
                                                             LPARAM lParam);

namespace bopcore {

namespace ed = ax::NodeEditor;

namespace {

static constexpr uintptr_t MCU_IC_NODE_ID = 900000;
static constexpr uintptr_t MCU_IC_PIN_BASE = 9000000;
static constexpr uintptr_t COMP_PIN_STRIDE = 16;

inline uintptr_t makePinId(int compId, int pinIdx) {
  return static_cast<uintptr_t>(compId) * COMP_PIN_STRIDE +
         static_cast<uintptr_t>(pinIdx) + 1;
}

inline void decodePinId(uintptr_t pid, int &outCompId, int &outPinIdx) {
  if (pid == 0) {
    outCompId = 0;
    outPinIdx = 0;
    return;
  }
  uintptr_t v = pid - 1;
  outCompId = static_cast<int>(v / COMP_PIN_STRIDE);
  outPinIdx = static_cast<int>(v % COMP_PIN_STRIDE);
}

ImVec4 voltageColorIm(double v) {
  if (v > 3.8)
    return ImVec4(0.82f, 0.14f, 0.14f, 1.0f); // 5V crimson
  if (v > 2.2)
    return ImVec4(0.02f, 0.45f, 0.78f, 1.0f); // 3.3V cobalt blue
  if (v > 0.6)
    return ImVec4(0.80f, 0.48f, 0.02f, 1.0f); // analog amber
  return ImVec4(0.08f, 0.52f, 0.24f, 1.0f);   // 0V emerald
}

std::string toLowerCkt(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

struct CktStudioState {
  CircuitSimulator *sim = nullptr;
  IMcuEngine *engine = nullptr;
  BridgeManager *bridge = nullptr;
  BopProject *project = nullptr;
  NgspiceBackend *ngspice = nullptr;
  KeyboardMatrix *matrix = nullptr;
  McuDatasheet ds;

  HWND hwnd = nullptr;
  ID3D11Device *pd3dDevice = nullptr;
  ID3D11DeviceContext *pd3dContext = nullptr;
  IDXGISwapChain *pSwapChain = nullptr;
  ID3D11RenderTargetView *pMainRtv = nullptr;
  ed::EditorContext *edCtx = nullptr;

  bool done = false;
  bool simRunning = true;
  bool useNgspice = true;
  bool positionsSeeded = false;
  bool fitRequested = true;
  int selectedPreset = 0;
  int selectedCompId = 0;
  char searchBuf[64]{};
  std::string statusMsg = "Drag parts or click pins to wire. Rectangular MCU "
                          "IC displays live datasheet pins.";
  std::map<int, bool> syncedPos;
};

void createRenderTarget(CktStudioState *st) {
  if (!st || !st->pSwapChain || !st->pd3dDevice)
    return;
  ID3D11Texture2D *pBackBuffer = nullptr;
  if (SUCCEEDED(st->pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer))) &&
      pBackBuffer) {
    st->pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &st->pMainRtv);
    pBackBuffer->Release();
  }
}

void cleanupRenderTarget(CktStudioState *st) {
  if (st && st->pMainRtv) {
    st->pMainRtv->Release();
    st->pMainRtv = nullptr;
  }
}

bool createDeviceD3D(CktStudioState *st) {
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 2;
  sd.BufferDesc.Width = 0;
  sd.BufferDesc.Height = 0;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferDesc.RefreshRate.Numerator = 60;
  sd.BufferDesc.RefreshRate.Denominator = 1;
  sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = st->hwnd;
  sd.SampleDesc.Count = 1;
  sd.SampleDesc.Quality = 0;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

  D3D_FEATURE_LEVEL featureLevel;
  const D3D_FEATURE_LEVEL featureLevelArray[2] = {D3D_FEATURE_LEVEL_11_0,
                                                  D3D_FEATURE_LEVEL_10_0};
  HRESULT hr = D3D11CreateDeviceAndSwapChain(
      nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, featureLevelArray, 2,
      D3D11_SDK_VERSION, &sd, &st->pSwapChain, &st->pd3dDevice, &featureLevel,
      &st->pd3dContext);
  if (hr == DXGI_ERROR_UNSUPPORTED) {
    hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                                       0, featureLevelArray, 2, D3D11_SDK_VERSION,
                                       &sd, &st->pSwapChain, &st->pd3dDevice,
                                       &featureLevel, &st->pd3dContext);
  }
  if (FAILED(hr))
    return false;
  createRenderTarget(st);
  return true;
}

void cleanupDeviceD3D(CktStudioState *st) {
  cleanupRenderTarget(st);
  if (st->pSwapChain) {
    st->pSwapChain->Release();
    st->pSwapChain = nullptr;
  }
  if (st->pd3dContext) {
    st->pd3dContext->Release();
    st->pd3dContext = nullptr;
  }
  if (st->pd3dDevice) {
    st->pd3dDevice->Release();
    st->pd3dDevice = nullptr;
  }
}

const char *pinLabelFor(CompType t, int pin) {
  if (t == CompType::Ground)
    return "GND";
  if (t == CompType::Vcc5V)
    return "+5V";
  if (t == CompType::Vcc33V)
    return "+3.3V";
  if (t == CompType::McuPin)
    return "IO";
  if (t == CompType::FuncGen)
    return "OUT";
  if (t == CompType::Led)
    return pin == 0 ? "A(+)" : "K(-)";
  if (t == CompType::PushButton)
    return pin == 0 ? "IN" : "OUT";
  if (t == CompType::Potentiometer)
    return pin == 0 ? "VCC" : (pin == 1 ? "WIPER" : "GND");
  if (t == CompType::NpnTransistor)
    return pin == 0 ? "B" : (pin == 1 ? "C" : "E");
  if (t == CompType::LogicNot)
    return pin == 0 ? "IN" : "OUT";
  if (t == CompType::LogicAnd || t == CompType::LogicOr ||
      t == CompType::LogicXor) {
    return pin == 0 ? "A" : (pin == 1 ? "B" : "Y");
  }
  if (t == CompType::SevenSegment)
    return pin == 0 ? "A" : (pin == 1 ? "B" : (pin == 2 ? "C" : "GND"));
  return pin == 0 ? "1" : "2";
}

LRESULT CALLBACK CktStudioWndProc(HWND hwnd, UINT msg, WPARAM wParam,
                                  LPARAM lParam) {
  if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
    return true;

  auto *st = reinterpret_cast<CktStudioState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  switch (msg) {
  case WM_SIZE:
    if (st && st->pd3dDevice && wParam != SIZE_MINIMIZED) {
      cleanupRenderTarget(st);
      st->pSwapChain->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam),
                                    DXGI_FORMAT_UNKNOWN, 0);
      createRenderTarget(st);
    }
    return 0;
  case WM_CLOSE:
    if (st)
      st->done = true;
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void renderStudioFrame(CktStudioState *st) {
  ImGui_ImplDX11_NewFrame();
  ImGui_ImplWin32_NewFrame();
  ImGui::NewFrame();

  ImGuiIO &io = ImGui::GetIO();
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGuiWindowFlags rootFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBringToFrontOnFocus;

  ImGui::Begin("BopCore Circuit & Mixed-Signal Studio", nullptr, rootFlags);

  // 1. Top Toolbar
  {
    if (ImGui::Button(st->simRunning ? "Pause Sim" : "Run Sim")) {
      st->simRunning = !st->simRunning;
    }
    ImGui::SameLine();
    bool ngOk = st->ngspice && st->ngspice->isAvailable();
    if (ngOk) {
      ImGui::Checkbox("ngspice+XSPICE", &st->useNgspice);
    } else {
      ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f),
                         "[MNA Solver Active]");
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(250);
    auto presets = CircuitSimulator::presetNames();
    if (ImGui::BeginCombo("##PresetCombo",
                          presets[st->selectedPreset].c_str())) {
      for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
        bool sel = (i == st->selectedPreset);
        if (ImGui::Selectable(presets[i].c_str(), sel)) {
          st->selectedPreset = i;
          st->sim->loadPreset(i);
          st->syncedPos.clear();
          st->fitRequested = true;
          if (st->ngspice && st->useNgspice) {
            st->ngspice->loadNetlist(
                CircuitImporter::exportSpiceNetlist(*st->sim));
          }
          st->statusMsg = "Loaded preset: " + presets[i];
        }
      }
      ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Fit View"))
      st->fitRequested = true;
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
      st->sim->clear();
      st->syncedPos.clear();
      st->selectedCompId = 0;
    }
    ImGui::SameLine();
    if (ImGui::Button("Import (.circ/.asc/.net/.kicad/.fzz/.dig/Wokwi)")) {
      char path[MAX_PATH] = "";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = st->hwnd;
      ofn.lpstrFilter =
          "All Schematics & "
          "Netlists\0*.bopckt;*.circ;*.asc;*.net;*.cir;*.sp;*.spice;*.kicad_"
          "sch;*.sch;*.dig;*.sim1;*.fzz;*.json;*.cjs\0All Files (*.*)\0*.*\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.Flags = OFN_FILEMUSTEXIST;
      if (GetOpenFileNameA(&ofn)) {
        CircuitImportResult ir = CircuitImporter::importFile(path, *st->sim);
        st->syncedPos.clear();
        st->fitRequested = true;
        st->statusMsg = ir.summary;
        if (ir.ok && st->project) {
          st->project->circuit.format = ir.detectedFormat;
          st->project->circuit.sourceFile = path;
          st->project->circuit.bopcktJson = st->sim->toJson();
          st->project->circuit.spiceNetlist = ir.spiceNetlist;
        }
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Save .bopckt")) {
      char path[MAX_PATH] = "circuit.bopckt";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = st->hwnd;
      ofn.lpstrFilter = "BopCore Circuit (*.bopckt)\0*.bopckt\0SPICE Netlist "
                        "(*.cir)\0*.cir\0KiCad Netlist (*.net)\0*.net\0Wokwi "
                        "Diagram (*.json)\0*.json\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.lpstrDefExt = "bopckt";
      ofn.Flags = OFN_OVERWRITEPROMPT;
      if (GetSaveFileNameA(&ofn)) {
        std::string sp(path);
        std::string out;
        if (sp.find(".cir") != std::string::npos)
          out = CircuitImporter::exportSpiceNetlist(*st->sim);
        else if (sp.find(".net") != std::string::npos)
          out = CircuitImporter::exportKicadNetlist(*st->sim);
        else if (sp.find(".json") != std::string::npos)
          out = CircuitImporter::exportWokwiDiagramJson(*st->sim, st->ds.mcuId);
        else
          out = st->sim->toJson();
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f.write(out.data(), static_cast<std::streamsize>(out.size()));
        st->statusMsg = std::string("Saved circuit -> ") + path;
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Close"))
      st->done = true;
  }

  ImGui::Separator();

  float bottomH = 148.0f;
  float availH = std::max(240.0f, ImGui::GetContentRegionAvail().y - bottomH);

  // 2. Left Tinkercad-Style Parts Drawer + Property Inspector
  ImGui::BeginChild("PartsDrawer", ImVec2(240.0f, availH), true);
  {
    ImGui::TextColored(ImVec4(0.04f, 0.36f, 0.72f, 1.0f), "Parts Palette");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##PartSearch", "Search parts...", st->searchBuf,
                             sizeof(st->searchBuf));
    std::string q = toLowerCkt(st->searchBuf);

    struct PaletteDef {
      CompType type;
      const char *name;
      double defVal;
    };
    const PaletteDef palette[] = {
        {CompType::Resistor, "Resistor (220 Ohm)", 220.0},
        {CompType::Capacitor, "Capacitor (100 uF)", 100e-6},
        {CompType::Led, "LED Indicator", 0.0},
        {CompType::PushButton, "Pushbutton Switch", 0.0},
        {CompType::Potentiometer, "Potentiometer 10K", 0.5},
        {CompType::Vcc5V, "VCC 5V Rail", 0.0},
        {CompType::Vcc33V, "VCC 3.3V Rail", 0.0},
        {CompType::Ground, "Ground (GND)", 0.0},
        {CompType::McuPin, "MCU Pin Header", 0.0},
        {CompType::NpnTransistor, "NPN Transistor", 0.0},
        {CompType::DcMotor, "DC Motor", 0.0},
        {CompType::Buzzer, "Piezo Buzzer", 0.0},
        {CompType::SevenSegment, "7-Segment Display", 0.0},
        {CompType::LogicAnd, "74HC08 AND Gate", 0.0},
        {CompType::LogicOr, "74HC32 OR Gate", 0.0},
        {CompType::LogicNot, "74HC04 NOT Gate", 0.0},
        {CompType::LogicXor, "74HC86 XOR Gate", 0.0},
        {CompType::FuncGen, "Pulse/Sine Generator", 2.0},
    };

    ImGui::BeginChild("PaletteList", ImVec2(0, availH * 0.52f), false);
    for (const auto &pd : palette) {
      if (!q.empty() && toLowerCkt(pd.name).find(q) == std::string::npos)
        continue;
      if (ImGui::Button((std::string("+ ") + pd.name).c_str(),
                        ImVec2(-1.0f, 0.0f))) {
        int n = static_cast<int>(st->sim->components().size());
        int cid = st->sim->addComponent(pd.type, "", 220 + (n % 4) * 140,
                                        80 + (n / 4) * 110, pd.defVal, 0);
        st->selectedCompId = cid;
      }
    }
    ImGui::EndChild();

    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.68f, 0.38f, 0.02f, 1.0f),
                       "Component Inspector");
    CircuitComp *selComp = nullptr;
    for (auto &c : st->sim->componentsMut()) {
      if (c.id == st->selectedCompId) {
        selComp = &c;
        break;
      }
    }
    if (selComp) {
      ImGui::Text("%s (#%d)", selComp->label.c_str(), selComp->id);
      ImGui::Text("V: %.2f V | I: %.2f mA", selComp->lastVoltage,
                  selComp->lastCurrentMa);
      if (selComp->type == CompType::Resistor) {
        float rv = static_cast<float>(selComp->value);
        if (ImGui::SliderFloat("Ohms", &rv, 10.0f, 100000.0f, "%.0f",
                               ImGuiSliderFlags_Logarithmic)) {
          selComp->value = rv;
        }
      } else if (selComp->type == CompType::Potentiometer) {
        float w = static_cast<float>(selComp->value);
        if (ImGui::SliderFloat("Wiper", &w, 0.02f, 0.98f)) {
          st->sim->setPotentiometer(selComp->id, w);
        }
      } else if (selComp->type == CompType::PushButton) {
        if (ImGui::Button(selComp->closed ? "Release Switch" : "Press Switch",
                          ImVec2(-1, 0))) {
          st->sim->toggleButton(selComp->id);
        }
      } else if (selComp->type == CompType::McuPin) {
        ImGui::SliderInt("GPIO #", &selComp->mcuPinIndex, 0, 31);
        const PinSpec *ps = st->ds.findPinByGpioIndex(selComp->mcuPinIndex);
        if (ps) {
          ImGui::TextWrapped("Datasheet: %s (%s)", ps->name.c_str(),
                             ps->capSummary().c_str());
        }
      } else if (selComp->type == CompType::FuncGen) {
        float hz = static_cast<float>(selComp->value);
        if (ImGui::SliderFloat("Freq Hz", &hz, 0.2f, 20.0f))
          selComp->value = hz;
      }
      if (ImGui::Button("Delete Component", ImVec2(-1, 0))) {
        int delId = selComp->id;
        st->sim->removeComponent(delId);
        st->selectedCompId = 0;
      }
    } else {
      ImGui::TextWrapped(
          "Select any component node on the canvas to edit its properties.");
    }
  }
  ImGui::EndChild();

  ImGui::SameLine();

  // 3. Main Interactive Node-Editor Canvas (Clean Professional Light Theme)
  ImGui::BeginChild("CanvasPane", ImVec2(0, availH), false);
  {
    ed::SetCurrentEditor(st->edCtx);
    ed::PushStyleColor(ed::StyleColor_Bg, ImVec4(0.97f, 0.98f, 0.99f, 1.0f));
    ed::PushStyleColor(ed::StyleColor_Grid, ImVec4(0.86f, 0.89f, 0.93f, 1.0f));
    ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(1.0f, 1.0f, 1.0f, 0.98f));
    ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.70f, 0.76f, 0.84f, 1.0f));
    ed::Begin("BopCoreCircuitCanvas", ImVec2(0, 0));

    // 3a. Auto-generated Rectangular MCU IC Package Node from McuPinDatabase
    {
      ed::NodeId mcuNodeId(MCU_IC_NODE_ID);
      if (!st->syncedPos[static_cast<int>(MCU_IC_NODE_ID)]) {
        ed::SetNodePosition(mcuNodeId, ImVec2(-190.0f, 30.0f));
        st->syncedPos[static_cast<int>(MCU_IC_NODE_ID)] = true;
      }
      ed::PushStyleColor(ed::StyleColor_NodeBg,
                         ImVec4(0.95f, 0.97f, 1.0f, 0.98f));
      ed::PushStyleColor(ed::StyleColor_NodeBorder,
                         ImVec4(0.12f, 0.44f, 0.86f, 1.0f));
      ed::BeginNode(mcuNodeId);
      ImGui::TextColored(ImVec4(0.06f, 0.30f, 0.68f, 1.0f), "%s [%s]",
                         st->ds.name.c_str(), st->ds.packageName.c_str());
      ImGui::TextDisabled("%u MHz | %d-bit ADC",
                          st->ds.nominalClockHz / 1000000u,
                          st->ds.adcResolutionBits);
      ImGui::Spacing();

      uint64_t gpioOut = st->engine ? st->engine->readGpioOutputMask() : 0ULL;
      int shown = 0;
      for (const auto &pin : st->ds.pins) {
        if (pin.gpioIndex < 0)
          continue;
        if (++shown > 12)
          break; // Show compact interactive bank on IC block
        bool hi = ((gpioOut >> (pin.gpioIndex & 63)) & 1ULL) != 0;
        ed::PinId pid(MCU_IC_PIN_BASE + static_cast<uintptr_t>(pin.gpioIndex));
        ed::BeginPin(pid, ed::PinKind::Output);
        ImGui::TextColored(hi ? ImVec4(0.02f, 0.48f, 0.82f, 1.0f)
                              : ImVec4(0.28f, 0.34f, 0.42f, 1.0f),
                           "%s [%s] %s", pin.name.c_str(), hi ? "HI" : "LO",
                           pin.hasCap(PIN_CAP_ADC) ? "ADC" : "");
        ed::EndPin();
      }
      ed::EndNode();
      ed::PopStyleColor(2);
    }

    // 3b. Render Circuit Components as Tinkercad-style Interactive Cards
    for (auto &c : st->sim->componentsMut()) {
      ed::NodeId nid(static_cast<uintptr_t>(c.id));
      if (!st->syncedPos[c.id]) {
        ed::SetNodePosition(nid, ImVec2(static_cast<float>(c.x) * 1.45f,
                                        static_cast<float>(c.y) * 1.35f));
        st->syncedPos[c.id] = true;
      }

      ImVec4 borderCol = (c.id == st->selectedCompId)
                             ? ImVec4(0.85f, 0.48f, 0.02f, 1.0f)
                             : ImVec4(0.68f, 0.74f, 0.82f, 1.0f);
      ImVec4 bgCol(1.0f, 1.0f, 1.0f, 0.98f);
      if (c.type == CompType::Led && c.lastCurrentMa > 1.0) {
        float glow =
            std::min(1.0f, 0.60f + static_cast<float>(c.lastCurrentMa) * 0.03f);
        bgCol = ImVec4(0.86f, 0.96f, glow, 0.98f);
        borderCol = ImVec4(0.02f, 0.56f, 0.88f, 1.0f);
      } else if (c.type == CompType::PushButton && c.closed) {
        bgCol = ImVec4(0.88f, 0.98f, 0.90f, 0.98f);
        borderCol = ImVec4(0.10f, 0.65f, 0.28f, 1.0f);
      } else if (c.type == CompType::McuPin) {
        bgCol = ImVec4(0.93f, 0.96f, 1.0f, 0.98f);
        borderCol = ImVec4(0.18f, 0.48f, 0.88f, 1.0f);
      }

      ed::PushStyleColor(ed::StyleColor_NodeBg, bgCol);
      ed::PushStyleColor(ed::StyleColor_NodeBorder, borderCol);
      ed::BeginNode(nid);

      ImGui::Text("%s", c.label.c_str());
      if (c.type == CompType::Led) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImU32 bulbCol = (c.lastCurrentMa > 1.0) ? IM_COL32(2, 165, 240, 255)
                                                : IM_COL32(180, 190, 204, 255);
        dl->AddCircleFilled(ImVec2(p.x + 42.0f, p.y + 10.0f), 8.0f, bulbCol);
        ImGui::Dummy(ImVec2(84.0f, 20.0f));
      } else if (c.type == CompType::DcMotor) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 ctr(p.x + 42.0f, p.y + 12.0f);
        dl->AddCircle(ctr, 10.0f, IM_COL32(202, 118, 4, 255), 16, 2.0f);
        dl->AddLine(
            ctr,
            ImVec2(ctr.x + 9.0f * std::cos(static_cast<float>(c.rotorAngle)),
                   ctr.y + 9.0f * std::sin(static_cast<float>(c.rotorAngle))),
            IM_COL32(202, 118, 4, 255), 2.0f);
        ImGui::Dummy(ImVec2(84.0f, 24.0f));
      } else if (c.type == CompType::PushButton) {
        if (ImGui::SmallButton(c.closed ? "CLOSED [Click]" : "OPEN [Click]")) {
          st->sim->toggleButton(c.id);
        }
      } else if (c.type == CompType::Potentiometer) {
        float w = static_cast<float>(c.value);
        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::SliderFloat("##w", &w, 0.02f, 0.98f, "%.2f")) {
          st->sim->setPotentiometer(c.id, w);
        }
      }

      ImGui::TextColored(ImVec4(0.30f, 0.36f, 0.44f, 1.0f), "%.2fV / %.1fmA",
                         c.lastVoltage, c.lastCurrentMa);

      for (size_t p = 0; p < c.pinNodes.size(); ++p) {
        ed::PinId pid(makePinId(c.id, static_cast<int>(p)));
        ed::PinKind kind = (p == 0 && c.pinNodes.size() > 1)
                               ? ed::PinKind::Input
                               : ed::PinKind::Output;
        ed::BeginPin(pid, kind);
        double nv = st->sim->nodeVoltage(c.pinNodes[p]);
        ImGui::TextColored(voltageColorIm(nv), "o %s",
                           pinLabelFor(c.type, static_cast<int>(p)));
        ed::EndPin();
      }

      ed::EndNode();
      ed::PopStyleColor(2);

      if (ed::IsNodeSelected(nid)) {
        st->selectedCompId = c.id;
      }
      ImVec2 npos = ed::GetNodePosition(nid);
      c.x = static_cast<int>(npos.x / 1.45f);
      c.y = static_cast<int>(npos.y / 1.35f);
    }

    // 3c. Render Wires + Animated Current Flow
    const auto &wires = st->sim->wires();
    for (size_t i = 0; i < wires.size(); ++i) {
      const auto &w = wires[i];
      ed::LinkId lid(static_cast<uintptr_t>(100000 + i));
      ed::PinId pa(makePinId(w.fromCompId, w.fromPin));
      ed::PinId pb(makePinId(w.toCompId, w.toPin));
      double nv = st->sim->nodeVoltage(w.nodeId);
      ed::Link(lid, pa, pb, voltageColorIm(nv), 2.5f);
      if (nv > 1.0) {
        ed::Flow(lid);
      }
    }

    // 3d. Interactive Wire Creation (supports wiring directly from Rectangular
    // MCU IC pins!)
    if (ed::BeginCreate(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), 2.5f)) {
      ed::PinId pA, pB;
      if (ed::QueryNewLink(&pA, &pB)) {
        if (pA && pB && pA != pB && ed::AcceptNewItem()) {
          auto resolveOrSpawnMcuPin = [&](uintptr_t rawPid, int &outCid,
                                          int &outPin) {
            if (rawPid >= MCU_IC_PIN_BASE) {
              int gpioIdx = static_cast<int>(rawPid - MCU_IC_PIN_BASE);
              for (const auto &c : st->sim->components()) {
                if (c.type == CompType::McuPin && c.mcuPinIndex == gpioIdx) {
                  outCid = c.id;
                  outPin = 0;
                  return;
                }
              }
              const PinSpec *spec = st->ds.findPinByGpioIndex(gpioIdx);
              std::string lbl =
                  spec ? spec->name : ("GPIO" + std::to_string(gpioIdx));
              outCid =
                  st->sim->addComponent(CompType::McuPin, lbl, 40,
                                        80 + (gpioIdx % 6) * 55, 0.0, gpioIdx);
              outPin = 0;
            } else {
              decodePinId(rawPid, outCid, outPin);
            }
          };
          int c1 = 0, pin1 = 0, c2 = 0, pin2 = 0;
          resolveOrSpawnMcuPin(pA.Get(), c1, pin1);
          resolveOrSpawnMcuPin(pB.Get(), c2, pin2);
          if (c1 > 0 && c2 > 0) {
            st->sim->connectPins(c1, pin1, c2, pin2);
            st->statusMsg = "Wire connected.";
          }
        }
      }
    }
    ed::EndCreate();

    // 3e. Interactive Wire / Component Deletion
    if (ed::BeginDelete()) {
      ed::LinkId lid;
      while (ed::QueryDeletedLink(&lid)) {
        size_t idx = lid.Get() >= 100000
                         ? static_cast<size_t>(lid.Get() - 100000)
                         : SIZE_MAX;
        if (idx < st->sim->wires().size() && ed::AcceptDeletedItem()) {
          auto w = st->sim->wires()[idx];
          st->sim->removeWireBetween(w.fromCompId, w.fromPin, w.toCompId,
                                     w.toPin);
        }
      }
      ed::NodeId nid;
      while (ed::QueryDeletedNode(&nid)) {
        if (nid.Get() != MCU_IC_NODE_ID && ed::AcceptDeletedItem()) {
          st->sim->removeComponent(static_cast<int>(nid.Get()));
        }
      }
    }
    ed::EndDelete();

    if (st->fitRequested) {
      ed::NavigateToContent(0.0f);
      st->fitRequested = false;
    }

    ed::End();
    ed::PopStyleColor(4);
    ed::SetCurrentEditor(nullptr);
  }
  ImGui::EndChild();

  // 4. Bottom 2-Channel Oscilloscope & Status Strip
  ImGui::BeginChild("ScopeDock", ImVec2(0, 0), true);
  {
    ImGui::TextColored(
        ImVec4(0.04f, 0.36f, 0.72f, 1.0f),
        "Oscilloscope   CH1: Source/MCU (Blue)   CH2: Node/Cap (Amber)   |   %s",
        st->statusMsg.c_str());

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 sz = ImGui::GetContentRegionAvail();
    if (sz.x > 40.0f && sz.y > 30.0f) {
      dl->AddRectFilled(pos, ImVec2(pos.x + sz.x, pos.y + sz.y),
                        IM_COL32(250, 251, 253, 255), 4.0f);
      dl->AddRect(pos, ImVec2(pos.x + sz.x, pos.y + sz.y),
                  IM_COL32(203, 213, 225, 255), 4.0f);
      const auto &hist = st->sim->scopeHistory();
      if (hist.size() > 1) {
        for (size_t i = 1; i < hist.size(); ++i) {
          float x0 = pos.x + (static_cast<float>(i - 1) / 160.0f) * sz.x;
          float x1 = pos.x + (static_cast<float>(i) / 160.0f) * sz.x;
          float y0a =
              pos.y + sz.y - 6.0f -
              static_cast<float>(std::clamp(hist[i - 1].ch1V / 5.5, 0.0, 1.0)) *
                  (sz.y - 12.0f);
          float y1a =
              pos.y + sz.y - 6.0f -
              static_cast<float>(std::clamp(hist[i].ch1V / 5.5, 0.0, 1.0)) *
                  (sz.y - 12.0f);
          float y0b =
              pos.y + sz.y - 6.0f -
              static_cast<float>(std::clamp(hist[i - 1].ch2V / 5.5, 0.0, 1.0)) *
                  (sz.y - 12.0f);
          float y1b =
              pos.y + sz.y - 6.0f -
              static_cast<float>(std::clamp(hist[i].ch2V / 5.5, 0.0, 1.0)) *
                  (sz.y - 12.0f);
          dl->AddLine(ImVec2(x0, y0a), ImVec2(x1, y1a),
                      IM_COL32(2, 132, 199, 255), 2.0f);
          dl->AddLine(ImVec2(x0, y0b), ImVec2(x1, y1b),
                      IM_COL32(217, 119, 6, 255), 2.0f);
        }
      }
    }
  }
  ImGui::EndChild();

  ImGui::End();

  ImGui::Render();
  const float clearCol[4] = {0.96f, 0.97f, 0.98f, 1.0f};
  st->pd3dContext->OMSetRenderTargets(1, &st->pMainRtv, nullptr);
  st->pd3dContext->ClearRenderTargetView(st->pMainRtv, clearCol);
  ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
  st->pSwapChain->Present(1, 0);
}

} // namespace

void showCircuitStudioDialog(HWND parent, HINSTANCE hInst,
                             CircuitSimulator *sim, IMcuEngine *engine,
                             BridgeManager *bridge, BopProject *project,
                             NgspiceBackend *ngspice, KeyboardMatrix *matrix) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSEXA wc{sizeof(wc),
                   CS_CLASSDC,
                   CktStudioWndProc,
                   0,
                   0,
                   hInst,
                   LoadIconA(hInst, MAKEINTRESOURCEA(1)),
                   LoadCursorA(nullptr, IDC_ARROW),
                   nullptr,
                   nullptr,
                   "BopCoreImGuiCircuitWnd",
                   LoadIconA(hInst, MAKEINTRESOURCEA(1))};
    RegisterClassExA(&wc);
    reg = true;
  }

  CktStudioState st;
  st.sim = sim;
  st.engine = engine;
  st.bridge = bridge;
  st.project = project;
  st.ngspice = ngspice;
  st.matrix = matrix;
  std::string mcuId =
      project ? project->mcuId : (engine ? engine->deviceId() : "lpc2148");
  st.ds = McuPinDatabase::getDatasheet(mcuId);

  RECT pr{};
  GetWindowRect(parent, &pr);
  int w = 1160, h = 740;
  EnableWindow(parent, FALSE);
  st.hwnd = CreateWindowExA(
      0, "BopCoreImGuiCircuitWnd",
      "BopCore - Tinkercad-Style Circuit & ngspice Mixed-Signal Studio",
      WS_OVERLAPPEDWINDOW | WS_VISIBLE,
      pr.left + ((pr.right - pr.left) - w) / 2,
      pr.top + ((pr.bottom - pr.top) - h) / 2, w, h, parent, nullptr, hInst,
      nullptr);
  SetWindowLongPtrA(st.hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

  if (!createDeviceD3D(&st)) {
    cleanupDeviceD3D(&st);
    DestroyWindow(st.hwnd);
    EnableWindow(parent, TRUE);
    MessageBoxA(parent, "Failed to initialize DirectX 11 for Circuit Studio.",
                "BopCore", MB_OK | MB_ICONERROR);
    return;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::StyleColorsLight();
  ImGuiStyle &style = ImGui::GetStyle();
  style.WindowRounding = 4.0f;
  style.FrameRounding = 3.0f;
  style.FrameBorderSize = 1.0f;
  style.Colors[ImGuiCol_WindowBg] = ImVec4(0.97f, 0.98f, 0.99f, 1.00f);
  style.Colors[ImGuiCol_ChildBg] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
  style.Colors[ImGuiCol_Border] = ImVec4(0.82f, 0.85f, 0.90f, 1.00f);
  ImGui_ImplWin32_Init(st.hwnd);
  ImGui_ImplDX11_Init(st.pd3dDevice, st.pd3dContext);

  ed::Config cfg;
  cfg.SettingsFile = nullptr;
  st.edCtx = ed::CreateEditor(&cfg);

  if (st.ngspice && st.ngspice->init() && st.sim) {
    st.ngspice->loadNetlist(CircuitImporter::exportSpiceNetlist(*st.sim));
  }

  DWORD lastTick = GetTickCount();
  MSG msg{};
  while (!st.done) {
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
      if (msg.message == WM_QUIT)
        st.done = true;
    }
    if (st.done)
      break;

    DWORD now = GetTickCount();
    if (st.simRunning && now - lastTick >= 25) {
      double dt = std::min(0.05, (now - lastTick) / 1000.0);
      lastTick = now;
      if (st.matrix && st.project && st.project->hidMatrix.enabled) {
        st.matrix->pollHostKeyboard();
        st.matrix->applyMatrixSignalsToMcu(st.engine);
      }
      if (st.sim) {
        std::vector<PinBinding> emptyB;
        PinRouter::syncStep(st.engine, st.ds, *st.sim,
                            st.useNgspice ? st.ngspice : nullptr, st.bridge, dt,
                            st.project ? st.project->circuit.bindings : emptyB);
      }
    }
    renderStudioFrame(&st);
  }

  if (st.project && st.sim) {
    st.project->circuit.bopcktJson = st.sim->toJson();
    st.project->circuit.spiceNetlist = CircuitImporter::exportSpiceNetlist(
        *st.sim, st.project->circuit.bindings);
  }

  if (st.edCtx) {
    ed::DestroyEditor(st.edCtx);
    st.edCtx = nullptr;
  }
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  cleanupDeviceD3D(&st);
  DestroyWindow(st.hwnd);
  EnableWindow(parent, TRUE);
  SetForegroundWindow(parent);
}

} // namespace bopcore
