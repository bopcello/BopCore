#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <d3d11.h>

#include "../circuit/circuit_importer.h"
#include "../circuit/circuit_units.h"
#include "../circuit/scope_engine.h"
#include "../core/pin_database.h"
#include "../core/pin_router.h"
#include "circuit_panel.h"
#include "component_explorer.h"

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
static constexpr uintptr_t MCU_IC_NODE_STRIDE = 1000;
static constexpr uintptr_t MCU_IC_PIN_BASE = 9000000;
static constexpr uintptr_t MCU_IC_PIN_STRIDE = 1000;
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
  std::vector<IMcuEngine *> extraEngines;
  BridgeManager *bridge = nullptr;
  BopProject *project = nullptr;
  NgspiceBackend *ngspice = nullptr;
  KeyboardMatrix *matrix = nullptr;
  McuDatasheet ds;
  std::vector<McuDatasheet> extraDatasheets;

  HWND hwnd = nullptr;
  ID3D11Device *pd3dDevice = nullptr;
  ID3D11DeviceContext *pd3dContext = nullptr;
  IDXGISwapChain *pSwapChain = nullptr;
  ID3D11RenderTargetView *pMainRtv = nullptr;
  ImGuiContext *imCtx = nullptr;
  ed::EditorContext *edCtx = nullptr;
  bool isEmbeddedChild = false;

  bool done = false;
  bool simRunning = true;
  bool useNgspice = true;
  bool positionsSeeded = false;
  bool fitRequested = true;
  bool inRender = false;
  bool pendingImport = false;
  bool pendingSave = false;
  bool pendingExport = false;
  int selectedCompId = 0;
  int inspectedCompId = 0;
  char searchBuf[128]{};
  std::string lastSearchQuery;
  int activeCatTab = 0;
  int lastCatTab = -1;
  bool catInitDone = false;
  std::vector<std::string> catTabs;
  std::vector<DbPartSummary> catResults;
  ComponentExplorerState explorer;
  char labelEditBuf[64]{};
  char valEditBuf[64]{};
  char potRTotalBuf[64]{};
  bool valEditInvalid = false;
  bool potRInvalid = false;
  char spiceCmdBuf[128] = "op";
  char customSpiceBuf[8192]{};
  std::vector<std::string> undoStack;
  std::vector<std::string> redoStack;
  bool hasClipboard = false;
  CircuitComp clipboardComp;
  bool spiceTextDirty = true;
  std::string statusMsg = "Drag parts or click pins to wire. Rectangular MCU "
                          "IC displays live datasheet pins.";
  std::map<int, bool> syncedPos;

  // Unlimited-channel LTspice-style Oscilloscope & High-Res Transient state
  bool probeMode = false;
  int nextProbeId = 1;
  std::vector<ScopeProbe> probes;
  bool viewHighRes = false;
  ScopeCapture highResCapture;
  char hrStartBuf[32] = "0s";
  char hrStopBuf[32] = "20ms";
  char hrStepBuf[32] = "auto";
  float scopeZoomX = 1.0f;
  float scopePanX = 0.0f; // 0..1 normalized start offset
  bool scopeTimeInvalid = false;
  ed::LinkId ctxLinkId{};
  ed::PinId ctxPinId{};
  ed::NodeId ctxNodeId{};
};

std::vector<McuSimState> collectMcuStates(const CktStudioState *st) {
  std::vector<McuSimState> states;
  auto pushEngine = [&](IMcuEngine *eng, const McuDatasheet &ds) {
    McuSimState ms;
    if (eng) {
      ms.gpioOutMask = eng->readGpioOutputMask();
      ms.gpioDirMask = eng->readGpioDirMask();
      ms.dac12Bit = eng->readDac12Bit();
    }
    ms.vHigh = (ds.vrefMv > 500) ? (ds.vrefMv / 1000.0) : 3.3;
    states.push_back(ms);
  };
  pushEngine(st->engine, st->ds);
  for (size_t i = 0; i < st->extraEngines.size(); ++i) {
    const McuDatasheet &eds =
        (i < st->extraDatasheets.size()) ? st->extraDatasheets[i] : st->ds;
    pushEngine(st->extraEngines[i], eds);
  }
  return states;
}

void addNodeProbe(CktStudioState *st, int nodeId,
                  const std::string &customLabel = "") {
  if (!st || nodeId < 0)
    return;
  for (const auto &p : st->probes) {
    if (p.quantity == ScopeQuantity::Voltage && p.compId == 0 &&
        p.nodeId == nodeId) {
      st->statusMsg = "Already probing " + p.label;
      return;
    }
  }
  ScopeProbe p;
  p.id = st->nextProbeId++;
  p.quantity = ScopeQuantity::Voltage;
  p.nodeId = nodeId;
  p.compId = 0;
  p.label = customLabel.empty() ? ("V(n" + std::to_string(nodeId) + ")")
                                : customLabel;
  p.color = nextScopeColor(st->probes.size());
  p.visible = true;
  st->probes.push_back(p);
  st->statusMsg = "Probed " + p.label + " (Channel " +
                  std::to_string(st->probes.size()) + ")";
}

void addCompProbe(CktStudioState *st, int compId, ScopeQuantity qty) {
  if (!st || compId <= 0 || !st->sim)
    return;
  const CircuitComp *comp = nullptr;
  for (const auto &c : st->sim->components()) {
    if (c.id == compId) {
      comp = &c;
      break;
    }
  }
  if (!comp)
    return;
  for (const auto &p : st->probes) {
    if (p.compId == compId && p.quantity == qty) {
      st->statusMsg = "Already probing " + p.label;
      return;
    }
  }
  ScopeProbe p;
  p.id = st->nextProbeId++;
  p.quantity = qty;
  p.compId = compId;
  p.nodeId = comp->pinNodes.empty() ? -1 : comp->pinNodes[0];
  std::string cname =
      comp->label.empty() ? ("C" + std::to_string(comp->id)) : comp->label;
  const char *prefix = (qty == ScopeQuantity::Voltage)   ? "V("
                       : (qty == ScopeQuantity::Current) ? "I("
                                                         : "P(";
  p.label = std::string(prefix) + cname + ")";
  p.color = nextScopeColor(st->probes.size());
  p.visible = true;
  st->probes.push_back(p);
  st->statusMsg = "Probed " + p.label + " (Channel " +
                  std::to_string(st->probes.size()) + ")";
}

void autoSeedProbes(CktStudioState *st) {
  if (!st || !st->sim)
    return;
  st->sim->syncNets();
  for (const auto &c : st->sim->components()) {
    if (c.pinNodes.empty())
      continue;
    if (c.type == CompType::McuPin || c.type == CompType::FuncGen ||
        c.type == CompType::Capacitor || c.type == CompType::Inductor ||
        c.type == CompType::Led) {
      int nid = c.pinNodes[0];
      if (nid > 0) {
        addNodeProbe(
            st, nid,
            "V(" + (c.label.empty() ? ("n" + std::to_string(nid)) : c.label) +
                ")");
      }
      if (st->probes.size() >= 4)
        break;
    }
  }
}

ScopeCapture buildLiveCapture(const CktStudioState *st) {
  ScopeCapture cap;
  cap.isHighRes = false;
  cap.engineUsed = (st->ngspice && st->useNgspice && st->ngspice->isAvailable())
                       ? "Live ngspice"
                       : "Live MNA";
  const auto &hist = st->sim->scopeHistory();
  if (hist.empty() || st->probes.empty())
    return cap;
  cap.tStart = hist.front().t;
  cap.tStop = hist.back().t;
  cap.time.reserve(hist.size());
  for (const auto &s : hist)
    cap.time.push_back(s.t);
  for (const auto &p : st->probes) {
    ScopeCapture::Series ser;
    ser.probeId = p.id;
    ser.label = p.label;
    ser.quantity = p.quantity;
    ser.color = p.color;
    ser.values.reserve(hist.size());
    for (const auto &s : hist) {
      double v = 0.0;
      if (p.compId > 0) {
        if (p.quantity == ScopeQuantity::Voltage)
          v = (p.nodeId >= 0) ? s.nodeV(p.nodeId) : s.compV(p.compId);
        else if (p.quantity == ScopeQuantity::Current)
          v = s.compI(p.compId);
        else
          v = s.compP(p.compId);
      } else if (p.nodeId >= 0) {
        v = s.nodeV(p.nodeId);
      }
      ser.values.push_back(v);
    }
    cap.series.push_back(std::move(ser));
  }
  cap.valid = true;
  return cap;
}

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
    hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, featureLevelArray, 2,
        D3D11_SDK_VERSION, &sd, &st->pSwapChain, &st->pd3dDevice, &featureLevel,
        &st->pd3dContext);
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
  const auto &desc = CircuitSimulator::describeComponent(t);
  if (pin >= 0 && pin < 4 && desc.pinNames[pin] != nullptr)
    return desc.pinNames[pin];
  return pin == 0 ? "1" : "2";
}

void loadCrispStudioFont(HWND hwnd) {
  ImGuiIO &io = ImGui::GetIO();
  UINT dpi = 96;
  if (hwnd) {
    HDC hdc = GetDC(hwnd);
    if (hdc) {
      int d = GetDeviceCaps(hdc, LOGPIXELSY);
      if (d >= 72)
        dpi = static_cast<UINT>(d);
      ReleaseDC(hwnd, hdc);
    }
  }
  // Match BopCore's native Segoe UI 9pt font size at the window's DPI
  float fontPx = static_cast<float>(MulDiv(9, static_cast<int>(dpi), 72));
  ImFontConfig fc;
  fc.OversampleH = 2;
  fc.OversampleV = 2;
  fc.PixelSnapH = true;
  const char *candidates[] = {
      "C:\\Windows\\Fonts\\segoeui.ttf",
      "C:\\Windows\\Fonts\\arial.ttf",
      "C:\\Windows\\Fonts\\tahoma.ttf",
  };
  for (const char *path : candidates) {
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
      if (io.Fonts->AddFontFromFileTTF(path, fontPx, &fc)) {
        io.FontGlobalScale = 1.0f;
        return;
      }
    }
  }
  io.Fonts->AddFontDefault();
}

void applyBopCoreLightStyle() {
  ImGui::StyleColorsLight();
  ImGuiStyle &style = ImGui::GetStyle();
  style.WindowRounding = 0.0f;
  style.ChildRounding = 0.0f;
  style.FrameRounding = 2.0f;
  style.PopupRounding = 2.0f;
  style.ScrollbarRounding = 2.0f;
  style.TabRounding = 2.0f;
  style.FrameBorderSize = 1.0f;
  style.WindowBorderSize = 1.0f;
  style.ChildBorderSize = 1.0f;
  style.WindowPadding = ImVec2(6.0f, 6.0f);
  style.FramePadding = ImVec2(6.0f, 3.0f);
  style.ItemSpacing = ImVec2(5.0f, 4.0f);
  style.ItemInnerSpacing = ImVec2(4.0f, 3.0f);

  ImVec4 *colors = style.Colors;
  colors[ImGuiCol_Text] = ImVec4(0.08f, 0.08f, 0.09f, 1.00f);
  colors[ImGuiCol_TextDisabled] = ImVec4(0.45f, 0.48f, 0.52f, 1.00f);
  colors[ImGuiCol_WindowBg] = ImVec4(0.94f, 0.95f, 0.96f, 1.00f);
  colors[ImGuiCol_ChildBg] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
  colors[ImGuiCol_PopupBg] = ImVec4(1.00f, 1.00f, 1.00f, 0.99f);
  colors[ImGuiCol_Border] = ImVec4(0.80f, 0.82f, 0.86f, 1.00f);
  colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
  colors[ImGuiCol_FrameBg] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
  colors[ImGuiCol_FrameBgHovered] = ImVec4(0.93f, 0.95f, 0.98f, 1.00f);
  colors[ImGuiCol_FrameBgActive] = ImVec4(0.88f, 0.91f, 0.96f, 1.00f);
  colors[ImGuiCol_Button] = ImVec4(0.94f, 0.95f, 0.97f, 1.00f);
  colors[ImGuiCol_ButtonHovered] = ImVec4(0.86f, 0.90f, 0.96f, 1.00f);
  colors[ImGuiCol_ButtonActive] = ImVec4(0.78f, 0.84f, 0.93f, 1.00f);
  colors[ImGuiCol_Header] = ImVec4(0.87f, 0.92f, 0.98f, 1.00f);
  colors[ImGuiCol_HeaderHovered] = ImVec4(0.80f, 0.88f, 0.97f, 1.00f);
  colors[ImGuiCol_HeaderActive] = ImVec4(0.72f, 0.83f, 0.96f, 1.00f);
  colors[ImGuiCol_Tab] = ImVec4(0.90f, 0.91f, 0.94f, 1.00f);
  colors[ImGuiCol_TabHovered] = ImVec4(0.96f, 0.97f, 0.99f, 1.00f);
  colors[ImGuiCol_TabSelected] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
  colors[ImGuiCol_TabDimmed] = ImVec4(0.90f, 0.91f, 0.94f, 1.00f);
  colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.96f, 0.97f, 0.98f, 1.00f);
  colors[ImGuiCol_CheckMark] = ImVec4(0.00f, 0.47f, 0.83f, 1.00f);
  colors[ImGuiCol_SliderGrab] = ImVec4(0.00f, 0.47f, 0.83f, 1.00f);
  colors[ImGuiCol_SliderGrabActive] = ImVec4(0.00f, 0.36f, 0.67f, 1.00f);
  colors[ImGuiCol_Separator] = ImVec4(0.82f, 0.84f, 0.88f, 1.00f);
  colors[ImGuiCol_ScrollbarBg] = ImVec4(0.95f, 0.96f, 0.97f, 1.00f);
  colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.75f, 0.78f, 0.82f, 1.00f);
  colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.62f, 0.66f, 0.72f, 1.00f);
  colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.50f, 0.54f, 0.60f, 1.00f);
}

void runPendingFileDialogs(CktStudioState *st) {
  if (!st || !st->sim)
    return;
  if (st->pendingImport) {
    st->pendingImport = false;
    char path[MAX_PATH] = "";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = st->hwnd;
    ofn.lpstrFilter = "Circuit "
                      "(*.bopckt;*.circ;*.asc;*.net;*.cir;*.sp;*.spice;*."
                      "kicad_sch;*.sch;*.dig;*.sim1;*.fzz;*.json;*.cjs)\0"
                      "*.bopckt;*.circ;*.asc;*.net;*.cir;*.sp;*.spice;*."
                      "kicad_sch;*.sch;*.dig;*.sim1;*.fzz;*.json;*.cjs\0"
                      "All Files (*.*)\0*.*\0";
    ofn.lpstrTitle = "Import Circuit";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST;
    if (GetOpenFileNameA(&ofn)) {
      CircuitImportResult ir = CircuitImporter::importFile(path, *st->sim);
      st->syncedPos.clear();
      st->fitRequested = true;
      st->spiceTextDirty = true;
      st->statusMsg = ir.summary;
      if (ir.ok && st->project) {
        st->project->circuit.format = ir.detectedFormat;
        st->project->circuit.sourceFile = path;
        st->project->circuit.bopcktJson = st->sim->toJson();
        st->project->circuit.spiceNetlist = ir.spiceNetlist;
      }
    }
  }
  if (st->pendingSave) {
    st->pendingSave = false;
    char path[MAX_PATH] = "circuit.bopckt";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = st->hwnd;
    ofn.lpstrFilter = "BopCore Circuit (*.bopckt)\0*.bopckt\0SPICE Netlist "
                      "(*.cir)\0*.cir\0KiCad Netlist (*.net)\0*.net\0Wokwi "
                      "Diagram (*.json)\0*.json\0";
    ofn.lpstrTitle = "Save Circuit";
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
  if (st->pendingExport) {
    st->pendingExport = false;
    ScopeCapture activeCap =
        st->viewHighRes ? st->highResCapture : buildLiveCapture(st);
    if (!activeCap.valid || activeCap.time.size() < 2) {
      st->statusMsg =
          "No waveform data to export (add probes or run High-Res first).";
    } else {
      char path[MAX_PATH] = "waveform.svg";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = st->hwnd;
      ofn.lpstrFilter =
          "Vector Graph SVG (*.svg)\0*.svg\0CSV Data (*.csv)\0*.csv\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.lpstrDefExt = "svg";
      ofn.Flags = OFN_OVERWRITEPROMPT;
      if (GetSaveFileNameA(&ofn)) {
        std::string sp(path);
        std::string low = toLowerCkt(sp);
        std::string err;
        bool ok = false;
        if (low.size() >= 4 && low.rfind(".csv") == low.size() - 4) {
          ok = exportScopeCsv(sp, activeCap, err);
        } else {
          ok = exportScopeSvg(sp, activeCap, 1400, 720, err);
        }
        st->statusMsg = ok ? ("Exported graph -> " + sp) : err;
      }
    }
  }
}

void renderStudioFrame(CktStudioState *st, UINT syncInterval = 1);

LRESULT CALLBACK CktStudioWndProc(HWND hwnd, UINT msg, WPARAM wParam,
                                  LPARAM lParam) {
  auto *st = reinterpret_cast<CktStudioState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN) {
    if (GetFocus() != hwnd)
      SetFocus(hwnd);
  }
  if (st && st->imCtx) {
    ImGui::SetCurrentContext(st->imCtx);
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
      return true;
  }

  switch (msg) {
  case WM_MOUSEACTIVATE:
    SetFocus(hwnd);
    return MA_ACTIVATE;
  case WM_GETDLGCODE:
    return DLGC_WANTALLKEYS;
  case WM_ERASEBKGND:
    return 1;
  case WM_PAINT: {
    PAINTSTRUCT ps;
    BeginPaint(hwnd, &ps);
    if (st && st->imCtx && st->pd3dDevice && st->pMainRtv && !st->inRender) {
      renderStudioFrame(st, 0);
    }
    EndPaint(hwnd, &ps);
    return 0;
  }
  case WM_SIZE:
    if (st && st->pd3dDevice && wParam != SIZE_MINIMIZED) {
      UINT w = LOWORD(lParam);
      UINT h = HIWORD(lParam);
      if (w > 0 && h > 0) {
        cleanupRenderTarget(st);
        st->pSwapChain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
        createRenderTarget(st);
        if (st->imCtx && st->pMainRtv && !st->inRender) {
          renderStudioFrame(st, 0);
        }
      }
    }
    return 0;
  case WM_CLOSE:
    if (st && !st->isEmbeddedChild)
      st->done = true;
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void renderStudioFrame(CktStudioState *st, UINT syncInterval) {
  if (!st || st->inRender || !st->imCtx || !st->pd3dDevice || !st->pMainRtv)
    return;
  if (!st->sim)
    return;

  struct RenderGuard {
    bool &flag;
    explicit RenderGuard(bool &f) : flag(f) { flag = true; }
    ~RenderGuard() { flag = false; }
  } guard(st->inRender);

  ImGui::SetCurrentContext(st->imCtx);
  ImGui_ImplDX11_NewFrame();
  ImGui_ImplWin32_NewFrame();
  ImGui::NewFrame();

  ImGuiIO &io = ImGui::GetIO();
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGuiWindowFlags rootFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBringToFrontOnFocus |
      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

  ImGui::Begin("Circuit Studio", nullptr, rootFlags);

  // Wrapping helper so toolbars adapt to any width with zero horizontal scroll
  float winRight =
      ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
  auto sameLineWrap = [&](float approxNextW) {
    float lastX2 = ImGui::GetItemRectMax().x;
    float nextX2 = lastX2 + ImGui::GetStyle().ItemSpacing.x + approxNextW;
    if (nextX2 < winRight)
      ImGui::SameLine();
  };

  auto itemTip = [&](const char *tip) {
    if (tip && tip[0] != '\0' && ImGui::IsItemHovered()) {
      ImGui::SetTooltip("%s", tip);
    }
  };

  // 1. Top Toolbar (no built-in sample presets, no duplicate What's this)
  {
    if (ImGui::Button(st->simRunning ? "Pause" : "Run")) {
      st->simRunning = !st->simRunning;
    }
    itemTip(st->simRunning ? "Pause circuit simulation"
                           : "Resume circuit simulation");
    bool ngOk = st->ngspice && st->ngspice->isAvailable();
    sameLineWrap(ngOk ? 75.0f : 95.0f);
    if (ngOk) {
      ImGui::Checkbox("ngspice", &st->useNgspice);
      itemTip("Use ngspice solver; uncheck for built-in MNA solver");
    } else {
      ImGui::TextColored(ImVec4(0.08f, 0.42f, 0.72f, 1.0f), "Built-in solver");
    }
    sameLineWrap(52.0f);
    const bool wasProbeMode = st->probeMode;
    if (wasProbeMode) {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.47f, 0.83f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                            ImVec4(0.00f, 0.40f, 0.74f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    }
    if (ImGui::Button("Probe")) {
      st->probeMode = !st->probeMode;
      st->statusMsg = st->probeMode
                          ? "Probe ON: click wire/pin/part (Shift=I, Alt=P)."
                          : "Probe OFF.";
    }
    if (wasProbeMode) {
      ImGui::PopStyleColor(3);
    }
    itemTip("Click wire/pin for voltage, Shift+Click for current, Alt+Click "
            "for power");
    sameLineWrap(36.0f);
    if (ImGui::Button("Fit"))
      st->fitRequested = true;
    itemTip("Fit schematic to view");
    sameLineWrap(46.0f);
    if (ImGui::Button("Clear")) {
      st->sim->clear();
      st->syncedPos.clear();
      st->probes.clear();
      st->highResCapture = ScopeCapture{};
      st->viewHighRes = false;
      st->selectedCompId = 0;
      st->inspectedCompId = 0;
      st->ctxLinkId = ed::LinkId();
      st->ctxPinId = ed::PinId();
      st->ctxNodeId = ed::NodeId();
      st->spiceTextDirty = true;
      st->statusMsg = "Cleared schematic.";
    }
    itemTip("Remove all components and wires");
    sameLineWrap(62.0f);
    if (ImGui::Button("Import...")) {
      st->pendingImport = true;
    }
    itemTip("Import a circuit schematic or netlist file");
    sameLineWrap(54.0f);
    if (ImGui::Button("Save...")) {
      st->pendingSave = true;
    }
    itemTip("Save circuit as .bopckt, SPICE, KiCad, or Wokwi JSON");
    if (!st->isEmbeddedChild) {
      sameLineWrap(48.0f);
      if (ImGui::Button("Close"))
        st->done = true;
      itemTip("Close Circuit Studio");
    }
  }

  ImGui::Separator();

  ImVec2 rootAvail = ImGui::GetContentRegionAvail();
  float bottomH = std::clamp(rootAvail.y * 0.34f, 165.0f, 250.0f);
  float availH = std::max(160.0f, rootAvail.y - bottomH - 4.0f);
  float drawerW = std::clamp(rootAvail.x * 0.34f, 185.0f, 260.0f);

  // 2. Left Modular Parts Drawer + Property Inspector
  ImGui::BeginChild("PartsDrawer", ImVec2(drawerW, availH), true);
  {
    if (!st->catInitDone) {
      st->catTabs.clear();
      st->catTabs.push_back("All");
      auto dbCats = ComponentDatabase::instance().getCatalogCategories();
      st->catTabs.insert(st->catTabs.end(), dbCats.begin(), dbCats.end());
      st->catInitDone = true;
    }

    if (ImGui::Button("Library Explorer (Ctrl+K)", ImVec2(-1.0f, 26.0f))) {
      openComponentExplorer(st->explorer, true);
    }
    itemTip("Open three-pane Component Library Explorer (Configurable Models & Manufacturer Parts)");
    ImGui::SetNextItemWidth(-1.0f);
    bool searchChanged =
        ImGui::InputTextWithHint("##PartSearch", "Quick search parts...",
                                 st->searchBuf, sizeof(st->searchBuf));
    itemTip("Search components by name, part number, or category");

    if (ImGui::BeginTabBar("CategoryPaletteTabs",
                           ImGuiTabBarFlags_FittingPolicyScroll |
                               ImGuiTabBarFlags_TabListPopupButton)) {
      for (int ti = 0; ti < static_cast<int>(st->catTabs.size()); ++ti) {
        if (ImGui::BeginTabItem(st->catTabs[ti].c_str())) {
          st->activeCatTab = ti;
          ImGui::EndTabItem();
        }
      }
      ImGui::EndTabBar();
    }

    if (st->activeCatTab < 0 ||
        st->activeCatTab >= static_cast<int>(st->catTabs.size())) {
      st->activeCatTab = 0;
    }
    if (!st->catTabs.empty() &&
        (searchChanged || st->activeCatTab != st->lastCatTab ||
         st->lastSearchQuery != st->searchBuf)) {
      st->lastCatTab = st->activeCatTab;
      st->lastSearchQuery = st->searchBuf;
      const std::string &cat =
          st->catTabs[static_cast<size_t>(st->activeCatTab)];
      st->catResults = ComponentDatabase::instance().searchParts(
          st->searchBuf, cat == "All" ? "ALL" : cat, 100);
      if (st->catResults.empty() && !ComponentDatabase::instance().isOpen()) {
        std::string q = toLowerCkt(st->searchBuf);
        for (const auto &d : CircuitSimulator::componentRegistry()) {
          if (cat != "All" && std::string(d.category) != cat)
            continue;
          if (!q.empty() &&
              toLowerCkt(d.paletteName).find(q) == std::string::npos &&
              toLowerCkt(d.category).find(q) == std::string::npos)
            continue;
          DbPartSummary p;
          p.partKey = std::string("CORE:") + d.name;
          p.sourceTable = "core";
          p.library = "Core";
          p.name = d.name;
          p.displayName = d.paletteName;
          p.uiCategory = d.category;
          p.pinCount = d.pinCount;
          p.defaultValue = d.defaultValue;
          p.valueUnit = d.valueUnit ? d.valueUnit : "";
          p.valueLabel = d.valueLabel ? d.valueLabel : "";
          p.hasEditableValue = d.hasEditableValue;
          p.isCore = true;
          st->catResults.push_back(std::move(p));
        }
      }
    }

    ImGui::BeginChild("PaletteList", ImVec2(0, availH * 0.42f), false);
    if (st->catResults.empty()) {
      ImGui::TextDisabled("No matching parts in this category.");
    }
    for (size_t i = 0; i < st->catResults.size(); ++i) {
      const auto &p = st->catResults[i];
      std::string btnLbl =
          "+ " + (p.displayName.empty() ? p.name : p.displayName);
      if (p.isCore && p.hasEditableValue && !p.valueUnit.empty()) {
        btnLbl += " (" +
                  formatEngineeringValue(p.defaultValue, p.valueUnit.c_str()) +
                  ")";
      }
      btnLbl += "##cat" + std::to_string(i);
      if (ImGui::Button(btnLbl.c_str(), ImVec2(-1.0f, 0.0f))) {
        int n = static_cast<int>(st->sim->components().size());
        int cid = st->sim->addDatabaseComponent(p, 220 + (n % 4) * 140,
                                                80 + (n / 4) * 110);
        st->selectedCompId = cid;
        st->spiceTextDirty = true;
        st->statusMsg = "Added: " + p.name + " [" + p.uiCategory + "]";
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s\nCategory: %s | Class: %s | Pins: %d\nTjMax: "
                          "%.0f C | RthJA: %.1f C/W | PdMax: %.2f W",
                          p.description.empty() ? p.name.c_str()
                                                : p.description.c_str(),
                          p.uiCategory.c_str(), p.mnaClass.c_str(), p.pinCount,
                          p.tjMaxC, p.rthJa, p.pdMaxW);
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
      if (st->inspectedCompId != selComp->id) {
        st->inspectedCompId = selComp->id;
        std::snprintf(st->labelEditBuf, sizeof(st->labelEditBuf), "%s",
                      selComp->label.c_str());
        std::snprintf(st->valEditBuf, sizeof(st->valEditBuf), "%s",
                      formatEngineeringInput(selComp->value).c_str());
        double rTot = (selComp->param2 > 1.0) ? selComp->param2 : 10000.0;
        std::snprintf(st->potRTotalBuf, sizeof(st->potRTotalBuf), "%s",
                      formatEngineeringInput(rTot).c_str());
        st->valEditInvalid = false;
        st->potRInvalid = false;
      }

      const auto &desc = CircuitSimulator::describeComponent(selComp->type);
      ImGui::Text("%s (#%d)", desc.name, selComp->id);
      if (!selComp->dbPartKey.empty()) {
        ImGui::TextDisabled("DB: %s", selComp->dbPartKey.c_str());
      }
      ImGui::Text("V: %.3f V | I: %.2f mA", selComp->lastVoltage,
                  selComp->lastCurrentMa);
      ImGui::Text("P: %.3f W | Tj: %.1f C (Max %.0f C)", selComp->powerWatts,
                  selComp->junctionTempC, selComp->tjMaxC);
      ImGui::TextDisabled("RthJA: %.1f C/W | PdMax: %.2f W", selComp->rthJa,
                          selComp->pdMaxW);
      if (selComp->overTempFault || selComp->overPowerFault ||
          selComp->fuseBlown) {
        ImGui::TextColored(ImVec4(0.90f, 0.12f, 0.12f, 1.0f), "FAULT:%s%s%s",
                           selComp->overTempFault ? " OVER-TEMP" : "",
                           selComp->overPowerFault ? " OVER-POWER" : "",
                           selComp->fuseBlown ? " FUSE-BLOWN" : "");
        if (ImGui::SmallButton("Reset Faults")) {
          st->sim->resetThermalAndFaults();
        }
      }

      ImGui::SetNextItemWidth(-1.0f);
      if (ImGui::InputText("##CompLabel", st->labelEditBuf,
                           sizeof(st->labelEditBuf),
                           ImGuiInputTextFlags_EnterReturnsTrue) ||
          ImGui::IsItemDeactivatedAfterEdit()) {
        if (st->labelEditBuf[0] != '\0') {
          selComp->label = st->labelEditBuf;
          st->spiceTextDirty = true;
        }
      }

      bool canEditVal = (selComp->hasEditableValue || desc.hasEditableValue) &&
                        selComp->type != CompType::Potentiometer;
      if (canEditVal) {
        const char *vLbl = !selComp->valueLabel.empty()
                               ? selComp->valueLabel.c_str()
                               : (desc.valueLabel ? desc.valueLabel : "Value");
        const char *vUnit = !selComp->valueUnit.empty()
                                ? selComp->valueUnit.c_str()
                                : (desc.valueUnit ? desc.valueUnit : "");
        ImGui::Text("%s (%s):", vLbl, vUnit);
        ImGui::SetNextItemWidth(-58.0f);
        bool enterPressed = ImGui::InputTextWithHint(
            "##EngVal", "e.g. 4.7k, 100u, 10m", st->valEditBuf,
            sizeof(st->valEditBuf), ImGuiInputTextFlags_EnterReturnsTrue);
        bool lostFocus = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        bool applyClicked = ImGui::Button("Set", ImVec2(-1.0f, 0.0f));
        if (enterPressed || lostFocus || applyClicked) {
          double parsed = 0.0;
          if (parseEngineeringValue(st->valEditBuf, parsed, true)) {
            selComp->value = parsed;
            std::snprintf(st->valEditBuf, sizeof(st->valEditBuf), "%s",
                          formatEngineeringInput(parsed).c_str());
            st->valEditInvalid = false;
            st->spiceTextDirty = true;
            st->statusMsg =
                selComp->label + " = " + formatEngineeringValue(parsed, vUnit);
          } else {
            st->valEditInvalid = true;
          }
        }
        if (st->valEditInvalid) {
          ImGui::TextColored(ImVec4(0.82f, 0.14f, 0.14f, 1.0f),
                             "Invalid value (try 4.7k, 100u, 10m)");
        } else {
          ImGui::TextDisabled(
              "Active: %s",
              formatEngineeringValue(selComp->value, vUnit).c_str());
        }
      } else if (selComp->type == CompType::Potentiometer) {
        ImGui::Text("Total R (Ohm):");
        ImGui::SetNextItemWidth(-58.0f);
        bool enterR = ImGui::InputTextWithHint(
            "##PotR", "e.g. 10k, 50k", st->potRTotalBuf,
            sizeof(st->potRTotalBuf), ImGuiInputTextFlags_EnterReturnsTrue);
        bool lostR = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        bool applyR = ImGui::Button("Set##Pot", ImVec2(-1.0f, 0.0f));
        if (enterR || lostR || applyR) {
          double parsed = 0.0;
          if (parseEngineeringValue(st->potRTotalBuf, parsed, true)) {
            selComp->param2 = parsed;
            std::snprintf(st->potRTotalBuf, sizeof(st->potRTotalBuf), "%s",
                          formatEngineeringInput(parsed).c_str());
            st->potRInvalid = false;
            st->spiceTextDirty = true;
          } else {
            st->potRInvalid = true;
          }
        }
        if (st->potRInvalid) {
          ImGui::TextColored(ImVec4(0.82f, 0.14f, 0.14f, 1.0f),
                             "Invalid resistance");
        }
        float w = static_cast<float>(selComp->value);
        if (ImGui::SliderFloat("Wiper", &w, 0.02f, 0.98f)) {
          st->sim->setPotentiometer(selComp->id, w);
          st->spiceTextDirty = true;
        }
      } else if (selComp->type == CompType::PushButton) {
        if (ImGui::Button(selComp->closed ? "Release Switch" : "Press Switch",
                          ImVec2(-1, 0))) {
          st->sim->toggleButton(selComp->id);
          st->spiceTextDirty = true;
        }
      } else if (selComp->type == CompType::McuPin) {
        if (ImGui::InputInt("MCU #", &selComp->mcuInstance)) {
          selComp->mcuInstance = std::clamp(selComp->mcuInstance, 0, 15);
          st->spiceTextDirty = true;
        }
        if (ImGui::InputInt("GPIO #", &selComp->mcuPinIndex)) {
          selComp->mcuPinIndex = std::clamp(selComp->mcuPinIndex, 0, 31);
          st->spiceTextDirty = true;
        }
        const McuDatasheet &refDs =
            (selComp->mcuInstance > 0 &&
             static_cast<size_t>(selComp->mcuInstance - 1) <
                 st->extraDatasheets.size())
                ? st->extraDatasheets[static_cast<size_t>(selComp->mcuInstance -
                                                          1)]
                : st->ds;
        const PinSpec *ps = refDs.findPinByGpioIndex(selComp->mcuPinIndex);
        if (ps) {
          ImGui::TextWrapped("Datasheet: %s (%s)", ps->name.c_str(),
                             ps->capSummary().c_str());
        }
      }
      if (ImGui::Button("Delete Component", ImVec2(-1, 0))) {
        int delId = selComp->id;
        st->sim->removeComponent(delId);
        st->selectedCompId = 0;
        st->inspectedCompId = 0;
        st->spiceTextDirty = true;
      }
    } else {
      st->inspectedCompId = 0;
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
    ed::PushStyleColor(ed::StyleColor_NodeBorder,
                       ImVec4(0.70f, 0.76f, 0.84f, 1.0f));
    ed::Begin("BopCoreCircuitCanvas", ImVec2(0, 0));

    // 3a. Auto-generated Rectangular MCU IC Package Nodes (supports 1 or
    // multiple MCUs)
    {
      std::vector<McuNodeSpec> mcusToDraw = st->sim->mcuNodes();
      if (mcusToDraw.empty() && !st->ds.mcuId.empty()) {
        mcusToDraw.push_back({0, st->ds.mcuId, st->ds.name, 3.3, -190, 30});
      }
      for (const auto &mn : mcusToDraw) {
        int inst = mn.instanceId;
        uintptr_t nodeIdVal =
            MCU_IC_NODE_ID + static_cast<uintptr_t>(inst) * MCU_IC_NODE_STRIDE;
        ed::NodeId mcuNodeId(nodeIdVal);
        if (!st->syncedPos[static_cast<int>(nodeIdVal)]) {
          ed::SetNodePosition(mcuNodeId,
                              ImVec2(static_cast<float>(mn.x) * 1.45f,
                                     static_cast<float>(mn.y) * 1.35f));
          st->syncedPos[static_cast<int>(nodeIdVal)] = true;
        }
        const McuDatasheet &mds =
            (inst > 0 &&
             static_cast<size_t>(inst - 1) < st->extraDatasheets.size())
                ? st->extraDatasheets[static_cast<size_t>(inst - 1)]
                : st->ds;
        IMcuEngine *meng =
            (inst == 0)
                ? st->engine
                : ((static_cast<size_t>(inst - 1) < st->extraEngines.size())
                       ? st->extraEngines[static_cast<size_t>(inst - 1)]
                       : nullptr);

        ed::PushStyleColor(ed::StyleColor_NodeBg,
                           ImVec4(0.95f, 0.97f, 1.0f, 0.98f));
        ed::PushStyleColor(ed::StyleColor_NodeBorder,
                           ImVec4(0.12f, 0.44f, 0.86f, 1.0f));
        ed::BeginNode(mcuNodeId);
        ImGui::TextColored(ImVec4(0.06f, 0.30f, 0.68f, 1.0f), "MCU#%d %s [%s]",
                           inst, mn.label.c_str(), mds.packageName.c_str());
        ImGui::TextDisabled("%.1fV | %u MHz | %d-bit ADC", mn.railVoltage,
                            mds.nominalClockHz / 1000000u,
                            mds.adcResolutionBits);
        ImGui::Spacing();

        uint64_t gpioOut = meng ? meng->readGpioOutputMask() : 0ULL;
        int shown = 0;
        for (const auto &pin : mds.pins) {
          if (pin.gpioIndex < 0)
            continue;
          if (++shown > 10)
            break;
          bool hi = ((gpioOut >> (pin.gpioIndex & 63)) & 1ULL) != 0;
          ed::PinId pid(MCU_IC_PIN_BASE +
                        static_cast<uintptr_t>(inst) * MCU_IC_PIN_STRIDE +
                        static_cast<uintptr_t>(pin.gpioIndex));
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
      if (c.type == CompType::Resistor || c.type == CompType::Capacitor ||
          c.type == CompType::Inductor || c.type == CompType::FuncGen) {
        const auto &desc = CircuitSimulator::describeComponent(c.type);
        ImGui::TextColored(
            ImVec4(0.06f, 0.36f, 0.72f, 1.0f), "%s",
            formatEngineeringValue(c.value, desc.valueUnit).c_str());
      }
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
        const char *pLbl = (p < c.pinNames.size() && !c.pinNames[p].empty())
                               ? c.pinNames[p].c_str()
                               : pinLabelFor(c.type, static_cast<int>(p));
        ImGui::TextColored(voltageColorIm(nv), "o %s", pLbl);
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
              uintptr_t rel = rawPid - MCU_IC_PIN_BASE;
              int mcuInst = static_cast<int>(rel / MCU_IC_PIN_STRIDE);
              int gpioIdx = static_cast<int>(rel % MCU_IC_PIN_STRIDE);
              for (const auto &c : st->sim->components()) {
                if (c.type == CompType::McuPin && c.mcuInstance == mcuInst &&
                    c.mcuPinIndex == gpioIdx) {
                  outCid = c.id;
                  outPin = 0;
                  return;
                }
              }
              const McuDatasheet &mds =
                  (mcuInst > 0 && static_cast<size_t>(mcuInst - 1) <
                                      st->extraDatasheets.size())
                      ? st->extraDatasheets[static_cast<size_t>(mcuInst - 1)]
                      : st->ds;
              const PinSpec *spec = mds.findPinByGpioIndex(gpioIdx);
              std::string lbl =
                  spec ? spec->name : ("GPIO" + std::to_string(gpioIdx));
              outCid = st->sim->addComponent(
                  CompType::McuPin, lbl, 40 + mcuInst * 30,
                  80 + (gpioIdx % 6) * 55, 0.0, gpioIdx, mcuInst);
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
            st->spiceTextDirty = true;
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
          st->undoStack.push_back(st->sim->toJson());
          if (st->undoStack.size() > 50)
            st->undoStack.erase(st->undoStack.begin());
          st->redoStack.clear();
          auto w = st->sim->wires()[idx];
          st->sim->removeWireBetween(w.fromCompId, w.fromPin, w.toCompId,
                                     w.toPin);
          st->spiceTextDirty = true;
        }
      }
      ed::NodeId nid;
      while (ed::QueryDeletedNode(&nid)) {
        bool isMcuIc =
            (nid.Get() >= MCU_IC_NODE_ID && nid.Get() < MCU_IC_PIN_BASE);
        if (!isMcuIc && ed::AcceptDeletedItem()) {
          st->undoStack.push_back(st->sim->toJson());
          if (st->undoStack.size() > 50)
            st->undoStack.erase(st->undoStack.begin());
          st->redoStack.clear();
          st->sim->removeComponent(static_cast<int>(nid.Get()));
          st->spiceTextDirty = true;
        }
      }
    }
    ed::EndDelete();

    // 3e-2. Keyboard Shortcuts: Ctrl+C, Ctrl+V, Ctrl+X, Ctrl+Z, Ctrl+Y, Ctrl+D,
    // Delete, Escape
    {
      ImGuiIO &io = ImGui::GetIO();
      if (!io.WantTextInput && st->sim) {
        auto pushUndo = [&]() {
          st->undoStack.push_back(st->sim->toJson());
          if (st->undoStack.size() > 50)
            st->undoStack.erase(st->undoStack.begin());
          st->redoStack.clear();
        };
        auto findSelectedComp = [&]() -> const CircuitComp * {
          for (const auto &c : st->sim->components()) {
            if (c.id == st->selectedCompId)
              return &c;
          }
          return nullptr;
        };
        auto pasteClipboard = [&]() {
          if (!st->hasClipboard)
            return;
          pushUndo();
          int newId = 0;
          if (!st->clipboardComp.dbPartKey.empty()) {
            DbPartSummary p = ComponentDatabase::instance().getCatalogPart(
                st->clipboardComp.dbPartKey);
            if (!p.partKey.empty())
              newId = st->sim->addDatabaseComponent(p, st->clipboardComp.x + 40,
                                                    st->clipboardComp.y + 30);
          }
          if (newId == 0) {
            newId = st->sim->addComponent(
                st->clipboardComp.type, st->clipboardComp.label + "_copy",
                st->clipboardComp.x + 40, st->clipboardComp.y + 30,
                st->clipboardComp.value, st->clipboardComp.mcuPinIndex,
                st->clipboardComp.mcuInstance);
          }
          for (auto &nc : st->sim->componentsMut()) {
            if (nc.id == newId) {
              nc.value = st->clipboardComp.value;
              nc.param2 = st->clipboardComp.param2;
              nc.label = st->clipboardComp.label + "_copy";
              break;
            }
          }
          st->selectedCompId = newId;
          st->clipboardComp.x += 40;
          st->clipboardComp.y += 30;
          st->positionsSeeded = false;
          st->spiceTextDirty = true;
          st->statusMsg = "Pasted component.";
        };

        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) {
          if (const CircuitComp *c = findSelectedComp()) {
            st->clipboardComp = *c;
            st->hasClipboard = true;
            st->statusMsg = "Copied " + c->label;
          }
        } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false)) {
          pasteClipboard();
        } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_X, false)) {
          if (const CircuitComp *c = findSelectedComp()) {
            st->clipboardComp = *c;
            st->hasClipboard = true;
            pushUndo();
            std::string lbl = c->label;
            st->sim->removeComponent(c->id);
            st->selectedCompId = 0;
            st->spiceTextDirty = true;
            st->statusMsg = "Cut " + lbl;
          }
        } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
          if (const CircuitComp *c = findSelectedComp()) {
            st->clipboardComp = *c;
            st->hasClipboard = true;
            pasteClipboard();
            st->statusMsg = "Duplicated " + c->label;
          }
        } else if (io.KeyCtrl &&
                   ((ImGui::IsKeyPressed(ImGuiKey_Z, false) && io.KeyShift) ||
                    ImGui::IsKeyPressed(ImGuiKey_Y, false))) {
          if (!st->redoStack.empty()) {
            st->undoStack.push_back(st->sim->toJson());
            std::string snap = st->redoStack.back();
            st->redoStack.pop_back();
            st->sim->fromJson(snap);
            st->syncedPos.clear();
            st->positionsSeeded = false;
            st->spiceTextDirty = true;
            st->statusMsg = "Redo applied.";
          }
        } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
          if (!st->undoStack.empty()) {
            st->redoStack.push_back(st->sim->toJson());
            std::string snap = st->undoStack.back();
            st->undoStack.pop_back();
            st->sim->fromJson(snap);
            st->syncedPos.clear();
            st->positionsSeeded = false;
            st->spiceTextDirty = true;
            st->statusMsg = "Undo applied.";
          }
        } else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
                   ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) {
          if (st->selectedCompId > 0) {
            pushUndo();
            st->sim->removeComponent(st->selectedCompId);
            st->selectedCompId = 0;
            st->spiceTextDirty = true;
            st->statusMsg = "Deleted selected component.";
          }
        } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
          st->selectedCompId = 0;
        }
      }
      // Show latest live simulation fault if any
      if (st->sim && !st->sim->faults().empty()) {
        const auto &lf = st->sim->faults().back();
        st->statusMsg = "[" + lf.severity + "] " + lf.label + ": " + lf.message;
      }
    }

    if (st->fitRequested) {
      ed::NavigateToContent(0.0f);
      st->fitRequested = false;
    }

    // 3f. LTspice-style Click-to-Probe (when Probe Mode is active) &
    // Right-Click Context Menus
    auto probePinId = [&](uintptr_t rawPid) {
      if (rawPid >= MCU_IC_PIN_BASE) {
        uintptr_t rel = rawPid - MCU_IC_PIN_BASE;
        int mcuInst = static_cast<int>(rel / MCU_IC_PIN_STRIDE);
        int gpioIdx = static_cast<int>(rel % MCU_IC_PIN_STRIDE);
        for (const auto &c : st->sim->components()) {
          if (c.type == CompType::McuPin && c.mcuInstance == mcuInst &&
              c.mcuPinIndex == gpioIdx && !c.pinNodes.empty()) {
            addNodeProbe(st, c.pinNodes[0], "V(" + c.label + ")");
            return;
          }
        }
        st->statusMsg =
            "Wire this MCU pin to a circuit node first to probe it.";
      } else {
        int cid = 0, pIdx = 0;
        decodePinId(rawPid, cid, pIdx);
        for (const auto &c : st->sim->components()) {
          if (c.id == cid && pIdx >= 0 &&
              static_cast<size_t>(pIdx) < c.pinNodes.size()) {
            std::string cname =
                c.label.empty() ? ("C" + std::to_string(c.id)) : c.label;
            addNodeProbe(st, c.pinNodes[static_cast<size_t>(pIdx)],
                         "V(" + cname + "." + std::to_string(pIdx + 1) + ")");
            return;
          }
        }
      }
    };

    if (st->probeMode && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        ImGui::IsWindowHovered(
            ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
      ed::LinkId hLink = ed::GetHoveredLink();
      ed::PinId hPin = ed::GetHoveredPin();
      ed::NodeId hNode = ed::GetHoveredNode();
      if (hLink) {
        size_t idx = hLink.Get() >= 100000
                         ? static_cast<size_t>(hLink.Get() - 100000)
                         : SIZE_MAX;
        if (idx < st->sim->wires().size()) {
          st->sim->syncNets();
          addNodeProbe(st, st->sim->wires()[idx].nodeId);
        }
      } else if (hPin) {
        st->sim->syncNets();
        probePinId(hPin.Get());
      } else if (hNode) {
        bool isMcuIc =
            (hNode.Get() >= MCU_IC_NODE_ID && hNode.Get() < MCU_IC_PIN_BASE);
        if (!isMcuIc) {
          ScopeQuantity q = ImGui::GetIO().KeyShift ? ScopeQuantity::Current
                            : ImGui::GetIO().KeyAlt ? ScopeQuantity::Power
                                                    : ScopeQuantity::Voltage;
          addCompProbe(st, static_cast<int>(hNode.Get()), q);
        }
      }
    }

    ed::Suspend();
    if (ed::ShowLinkContextMenu(&st->ctxLinkId)) {
      ImGui::OpenPopup("LinkProbeMenu");
    }
    if (ed::ShowPinContextMenu(&st->ctxPinId)) {
      ImGui::OpenPopup("PinProbeMenu");
    }
    if (ed::ShowNodeContextMenu(&st->ctxNodeId)) {
      bool isMcuIc = (st->ctxNodeId.Get() >= MCU_IC_NODE_ID &&
                      st->ctxNodeId.Get() < MCU_IC_PIN_BASE);
      if (!isMcuIc)
        ImGui::OpenPopup("NodeProbeMenu");
    }

    if (ImGui::BeginPopup("LinkProbeMenu")) {
      size_t idx = st->ctxLinkId.Get() >= 100000
                       ? static_cast<size_t>(st->ctxLinkId.Get() - 100000)
                       : SIZE_MAX;
      if (idx < st->sim->wires().size()) {
        int nid = st->sim->wires()[idx].nodeId;
        if (ImGui::MenuItem(
                ("Probe Wire Voltage V(n" + std::to_string(nid) + ")")
                    .c_str())) {
          st->sim->syncNets();
          addNodeProbe(st, st->sim->wires()[idx].nodeId);
        }
      }
      ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("PinProbeMenu")) {
      if (ImGui::MenuItem("Probe Pin Voltage")) {
        st->sim->syncNets();
        probePinId(st->ctxPinId.Get());
      }
      ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("NodeProbeMenu")) {
      int cid = static_cast<int>(st->ctxNodeId.Get());
      if (ImGui::MenuItem("Probe Voltage V(comp)")) {
        addCompProbe(st, cid, ScopeQuantity::Voltage);
      }
      if (ImGui::MenuItem("Probe Current I(comp)")) {
        addCompProbe(st, cid, ScopeQuantity::Current);
      }
      if (ImGui::MenuItem("Probe Power P(comp)")) {
        addCompProbe(st, cid, ScopeQuantity::Power);
      }
      ImGui::EndPopup();
    }
    ed::Resume();

    ed::End();
    ed::PopStyleColor(4);
    ed::SetCurrentEditor(nullptr);
  }
  ImGui::EndChild();

  // 4. Bottom Dock: Unlimited-Channel Oscilloscope + High-Res Transient +
  // SPICE Netlist
  ImGui::BeginChild("ScopeDock", ImVec2(0, 0), true,
                    ImGuiWindowFlags_NoScrollbar);
  {
    float dockRight =
        ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    auto dockSameLineWrap = [&](float approxNextW) {
      float lastX2 = ImGui::GetItemRectMax().x;
      float nextX2 = lastX2 + ImGui::GetStyle().ItemSpacing.x + approxNextW;
      if (nextX2 < dockRight)
        ImGui::SameLine();
    };
    if (ImGui::BeginTabBar("BottomStudioTabs")) {
      if (ImGui::BeginTabItem("Oscilloscope")) {
        // Top control bar: auto-wraps cleanly with zero horizontal scroll
        if (ImGui::RadioButton("Live", !st->viewHighRes)) {
          st->viewHighRes = false;
        }
        dockSameLineWrap(78.0f);
        if (ImGui::RadioButton("High-Res", st->viewHighRes)) {
          st->viewHighRes = true;
        }
        dockSameLineWrap(96.0f);
        ImGui::Text("Start:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(54.0f);
        ImGui::InputText("##HrStart", st->hrStartBuf, sizeof(st->hrStartBuf));
        dockSameLineWrap(96.0f);
        ImGui::Text("Stop:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(58.0f);
        ImGui::InputText("##HrStop", st->hrStopBuf, sizeof(st->hrStopBuf));
        dockSameLineWrap(96.0f);
        ImGui::Text("Step:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(54.0f);
        ImGui::InputText("##HrStep", st->hrStepBuf, sizeof(st->hrStepBuf));
        dockSameLineWrap(86.0f);
        if (ImGui::Button("Run High-Res")) {
          double tStart = 0.0, tStop = 0.02, tStep = 0.0;
          bool okStart = parseScopeTime(st->hrStartBuf, tStart, false);
          bool okStop = parseScopeTime(st->hrStopBuf, tStop, true);
          bool autoStep =
              (toLowerCkt(st->hrStepBuf) == "auto" || st->hrStepBuf[0] == '\0');
          bool okStep =
              autoStep ? true : parseScopeTime(st->hrStepBuf, tStep, false);
          if (!okStart || !okStop || !okStep || tStop <= tStart) {
            st->scopeTimeInvalid = true;
            st->statusMsg =
                "Invalid time span (use e.g. 0s, 1ps, 100ns, 20ms, 1Ts).";
          } else {
            st->scopeTimeInvalid = false;
            if (st->probes.empty())
              autoSeedProbes(st);
            auto mcuStates = collectMcuStates(st);
            st->highResCapture = runHighResTransient(
                *st->sim, st->ngspice, st->useNgspice, st->probes, tStart,
                tStop, autoStep ? 0.0 : tStep, mcuStates);
            st->viewHighRes = true;
            st->scopeZoomX = 1.0f;
            st->scopePanX = 0.0f;
            st->statusMsg = st->highResCapture.statusMsg;
          }
        }
        dockSameLineWrap(88.0f);
        if (ImGui::Button("Export Graph")) {
          st->pendingExport = true;
        }
        dockSameLineWrap(76.0f);
        if (ImGui::SmallButton("Reset Zoom")) {
          st->scopeZoomX = 1.0f;
          st->scopePanX = 0.0f;
        }
        if (st->scopeTimeInvalid) {
          dockSameLineWrap(66.0f);
          ImGui::TextColored(ImVec4(0.85f, 0.14f, 0.14f, 1.0f), "Bad time!");
        }

        // Split: Left Channel List (adaptive width) + Right Waveform Plot
        ImVec2 scopeAvail = ImGui::GetContentRegionAvail();
        float availScopeH = std::max(60.0f, scopeAvail.y);
        float chanW = std::clamp(scopeAvail.x * 0.34f, 145.0f, 225.0f);
        ImGui::BeginChild("ScopeChannels", ImVec2(chanW, availScopeH), true);
        {
          if (ImGui::SmallButton("+ Auto-Probe")) {
            autoSeedProbes(st);
          }
          ImGui::SameLine();
          if (ImGui::SmallButton("Clear All")) {
            st->probes.clear();
          }
          ImGui::Separator();
          if (st->probes.empty()) {
            ImGui::TextWrapped(
                "Click 'Probe Mode' or right-click any wire, pin, or "
                "component to add channels.");
          }
          int removeIdx = -1;
          for (size_t pi = 0; pi < st->probes.size(); ++pi) {
            auto &pr = st->probes[pi];
            ImGui::PushID(pr.id);
            ImGui::Checkbox("##vis", &pr.visible);
            ImGui::SameLine();
            ImVec4 colVec = ImGui::ColorConvertU32ToFloat4(pr.color);
            ImGui::ColorButton("##col", colVec, ImGuiColorEditFlags_NoTooltip,
                               ImVec2(10, 14));
            ImGui::SameLine();
            const char *u = (pr.quantity == ScopeQuantity::Voltage)   ? "V"
                            : (pr.quantity == ScopeQuantity::Current) ? "A"
                                                                      : "W";
            double liveVal = 0.0;
            if (pr.compId > 0) {
              for (const auto &c : st->sim->components()) {
                if (c.id == pr.compId) {
                  liveVal = (pr.quantity == ScopeQuantity::Voltage)
                                ? c.lastVoltage
                            : (pr.quantity == ScopeQuantity::Current)
                                ? (c.lastCurrentMa * 1e-3)
                                : c.powerWatts;
                  break;
                }
              }
            } else if (pr.nodeId >= 0) {
              liveVal = st->sim->nodeVoltage(pr.nodeId);
            }
            if (ImGui::SmallButton("x")) {
              removeIdx = static_cast<int>(pi);
            }
            ImGui::SameLine();
            ImGui::Text("%s %s", pr.label.c_str(),
                        formatEngineeringValue(liveVal, u).c_str());
            ImGui::PopID();
          }
          if (removeIdx >= 0) {
            st->probes.erase(st->probes.begin() + removeIdx);
          }
        }
        ImGui::EndChild();

        ImGui::SameLine();

        // Waveform Plot Canvas
        ImGui::BeginChild("ScopePlotPane", ImVec2(0, availScopeH), false);
        {
          ScopeCapture activeCap =
              st->viewHighRes ? st->highResCapture : buildLiveCapture(st);
          ImDrawList *dl = ImGui::GetWindowDrawList();
          ImVec2 pos = ImGui::GetCursorScreenPos();
          ImVec2 sz = ImGui::GetContentRegionAvail();
          if (sz.x > 60.0f && sz.y > 40.0f) {
            dl->AddRectFilled(pos, ImVec2(pos.x + sz.x, pos.y + sz.y),
                              IM_COL32(250, 251, 253, 255), 4.0f);
            dl->AddRect(pos, ImVec2(pos.x + sz.x, pos.y + sz.y),
                        IM_COL32(203, 213, 225, 255), 4.0f);

            const float padL = 56.0f, padR = 12.0f, padT = 14.0f, padB = 20.0f;
            float plotW = std::max(20.0f, sz.x - padL - padR);
            float plotH = std::max(20.0f, sz.y - padT - padB);
            ImVec2 p0(pos.x + padL, pos.y + padT);
            ImVec2 p1(p0.x + plotW, p0.y + plotH);

            // Handle mouse wheel zoom & drag pan inside plot
            ImGui::InvisibleButton("##ScopeHit", sz);
            bool hovered = ImGui::IsItemHovered();
            if (hovered) {
              float wheel = ImGui::GetIO().MouseWheel;
              if (wheel != 0.0f) {
                float factor = (wheel > 0.0f) ? 1.25f : 0.8f;
                st->scopeZoomX =
                    std::clamp(st->scopeZoomX * factor, 1.0f, 1000.0f);
                st->scopePanX =
                    std::clamp(st->scopePanX, 0.0f,
                               std::max(0.0f, 1.0f - 1.0f / st->scopeZoomX));
              }
              if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) &&
                  st->scopeZoomX > 1.0f) {
                float dxNorm = ImGui::GetIO().MouseDelta.x / plotW;
                st->scopePanX =
                    std::clamp(st->scopePanX - dxNorm / st->scopeZoomX, 0.0f,
                               std::max(0.0f, 1.0f - 1.0f / st->scopeZoomX));
              }
            }

            if (activeCap.valid && activeCap.time.size() > 1) {
              double fullT0 = activeCap.time.front();
              double fullT1 = activeCap.time.back();
              if (fullT1 <= fullT0)
                fullT1 = fullT0 + 1e-12;
              double fullSpan = fullT1 - fullT0;
              double viewSpan = fullSpan / static_cast<double>(st->scopeZoomX);
              double tMin =
                  fullT0 + static_cast<double>(st->scopePanX) * fullSpan;
              double tMax = tMin + viewSpan;

              // Auto-range Y across visible series inside [tMin, tMax]
              double yMin = 1e30, yMax = -1e30;
              for (size_t si = 0; si < activeCap.series.size(); ++si) {
                if (si < st->probes.size() && !st->probes[si].visible)
                  continue;
                const auto &vals = activeCap.series[si].values;
                for (size_t i = 0;
                     i < std::min(activeCap.time.size(), vals.size()); ++i) {
                  if (activeCap.time[i] < tMin || activeCap.time[i] > tMax)
                    continue;
                  double v = vals[i];
                  if (std::isfinite(v)) {
                    yMin = std::min(yMin, v);
                    yMax = std::max(yMax, v);
                  }
                }
              }
              if (yMin > yMax) {
                yMin = 0.0;
                yMax = 5.0;
              }
              if (std::abs(yMax - yMin) < 1e-12) {
                yMin -= 0.5;
                yMax += 0.5;
              } else {
                double m = (yMax - yMin) * 0.08;
                yMin -= m;
                yMax += m;
              }

              // Gridlines & axis labels
              for (int gx = 0; gx <= 4; ++gx) {
                float frac = static_cast<float>(gx) / 4.0f;
                float x = p0.x + frac * plotW;
                dl->AddLine(ImVec2(x, p0.y), ImVec2(x, p1.y),
                            IM_COL32(226, 232, 240, 255));
                double tv = tMin + static_cast<double>(frac) * viewSpan;
                std::string ts = formatEngineeringValue(tv, "s");
                dl->AddText(ImVec2(x - 18.0f, p1.y + 3.0f),
                            IM_COL32(71, 85, 105, 255), ts.c_str());
              }
              for (int gy = 0; gy <= 4; ++gy) {
                float frac = static_cast<float>(gy) / 4.0f;
                float y = p1.y - frac * plotH;
                dl->AddLine(ImVec2(p0.x, y), ImVec2(p1.x, y),
                            IM_COL32(226, 232, 240, 255));
                double yv = yMin + static_cast<double>(frac) * (yMax - yMin);
                std::string ys = formatEngineeringInput(yv);
                dl->AddText(ImVec2(pos.x + 4.0f, y - 6.0f),
                            IM_COL32(71, 85, 105, 255), ys.c_str());
              }

              // Plot traces (clipped to plot rect)
              dl->PushClipRect(p0, p1, true);
              for (size_t si = 0; si < activeCap.series.size(); ++si) {
                if (si < st->probes.size() && !st->probes[si].visible)
                  continue;
                const auto &ser = activeCap.series[si];
                size_t n = std::min(activeCap.time.size(), ser.values.size());
                if (n < 2)
                  continue;
                size_t stride = std::max<size_t>(1, n / 2000);
                ImVec2 prevPt{};
                bool hasPrev = false;
                for (size_t i = 0; i < n; i += stride) {
                  double t = activeCap.time[i];
                  float x =
                      p0.x + static_cast<float>((t - tMin) / viewSpan) * plotW;
                  float y = p1.y - static_cast<float>((ser.values[i] - yMin) /
                                                      (yMax - yMin)) *
                                       plotH;
                  ImVec2 curPt(x, y);
                  if (hasPrev) {
                    dl->AddLine(prevPt, curPt, ser.color, 1.8f);
                  }
                  prevPt = curPt;
                  hasPrev = true;
                }
              }
              dl->PopClipRect();

              // Crosshair readout on hover
              if (hovered) {
                float mx = std::clamp(ImGui::GetMousePos().x, p0.x, p1.x);
                dl->AddLine(ImVec2(mx, p0.y), ImVec2(mx, p1.y),
                            IM_COL32(100, 116, 139, 180));
                double tHover =
                    tMin + static_cast<double>((mx - p0.x) / plotW) * viewSpan;
                auto it = std::lower_bound(activeCap.time.begin(),
                                           activeCap.time.end(), tHover);
                size_t idx = static_cast<size_t>(
                    std::distance(activeCap.time.begin(), it));
                if (idx >= activeCap.time.size())
                  idx = activeCap.time.size() - 1;
                ImGui::BeginTooltip();
                ImGui::Text(
                    "t = %s (%s)",
                    formatEngineeringValue(activeCap.time[idx], "s").c_str(),
                    activeCap.engineUsed.c_str());
                for (size_t si = 0; si < activeCap.series.size(); ++si) {
                  if (si < st->probes.size() && !st->probes[si].visible)
                    continue;
                  const auto &ser = activeCap.series[si];
                  if (idx < ser.values.size()) {
                    const char *u =
                        (ser.quantity == ScopeQuantity::Voltage)   ? "V"
                        : (ser.quantity == ScopeQuantity::Current) ? "A"
                                                                   : "W";
                    ImGui::TextColored(
                        ImGui::ColorConvertU32ToFloat4(ser.color), "%s: %s",
                        ser.label.c_str(),
                        formatEngineeringValue(ser.values[idx], u).c_str());
                  }
                }
                ImGui::EndTooltip();
              }
            } else {
              dl->AddText(ImVec2(p0.x + 12.0f, p0.y + 12.0f),
                          IM_COL32(100, 116, 139, 255),
                          "No active traces. Use Probe Mode or + "
                          "Auto-Probe, or Run High-Res.");
            }
          }
        }
        ImGui::EndChild();
        ImGui::EndTabItem();
      }

      if (ImGui::BeginTabItem("SPICE Netlist")) {
        if (st->spiceTextDirty) {
          st->sim->syncNets();
          std::vector<PinBinding> emptyB;
          std::string net = CircuitImporter::exportSpiceNetlist(
              *st->sim, st->project ? st->project->circuit.bindings : emptyB);
          std::snprintf(st->customSpiceBuf, sizeof(st->customSpiceBuf), "%s",
                        net.c_str());
          st->spiceTextDirty = false;
        }

        bool ngAvail = st->ngspice && st->ngspice->isAvailable();
        ImGui::TextColored(
            ngAvail ? ImVec4(0.08f, 0.52f, 0.24f, 1.0f)
                    : ImVec4(0.80f, 0.35f, 0.02f, 1.0f),
            "%s", ngAvail ? "ngspice ready" : "Built-in solver active");
        dockSameLineWrap(125.0f);
        if (ImGui::SmallButton("Sync from Schematic")) {
          st->spiceTextDirty = true;
        }
        dockSameLineWrap(85.0f);
        if (ImGui::SmallButton("Load Netlist") && st->ngspice) {
          bool ok = st->ngspice->loadNetlist(st->customSpiceBuf);
          st->statusMsg = ok ? "Loaded custom SPICE netlist into ngspice."
                             : "ngspice rejected netlist (check SPICE log).";
        }
        dockSameLineWrap(160.0f);
        ImGui::SetNextItemWidth(150.0f);
        bool runCmdEnter = ImGui::InputTextWithHint(
            "##SpiceCmd", "op / tran 100u 20m", st->spiceCmdBuf,
            sizeof(st->spiceCmdBuf), ImGuiInputTextFlags_EnterReturnsTrue);
        dockSameLineWrap(36.0f);
        if ((ImGui::SmallButton("Run") || runCmdEnter) && st->ngspice) {
          st->ngspice->runCommand(st->spiceCmdBuf);
        }
        dockSameLineWrap(32.0f);
        if (ImGui::SmallButton(".op") && st->ngspice) {
          st->ngspice->runCommand("op");
        }
        dockSameLineWrap(92.0f);
        if (ImGui::SmallButton("tran 100u 20m") && st->ngspice) {
          st->ngspice->runCommand("tran 100u 20m");
        }
        dockSameLineWrap(56.0f);
        if (ImGui::SmallButton("print all") && st->ngspice) {
          st->ngspice->runCommand("print all");
        }

        float halfW = ImGui::GetContentRegionAvail().x * 0.48f;
        float remH = std::max(60.0f, ImGui::GetContentRegionAvail().y);
        ImGui::InputTextMultiline("##SpiceNetlistEdit", st->customSpiceBuf,
                                  sizeof(st->customSpiceBuf),
                                  ImVec2(halfW, remH));
        ImGui::SameLine();
        ImGui::BeginChild("NgspiceLogPane", ImVec2(0, remH), true);
        if (st->ngspice) {
          ImGui::TextUnformatted(st->ngspice->lastLog().c_str());
        } else {
          ImGui::TextDisabled("ngspice backend unavailable.");
        }
        ImGui::EndChild();
        ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
    }
  }
  ImGui::EndChild();

  ImGui::End();

  if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_K, false)) {
    openComponentExplorer(st->explorer, true);
  }
  {
    ExplorerAddResult addRes = renderComponentExplorer(st->explorer, st->sim);
    if (addRes.added) {
      st->selectedCompId = addRes.compId;
      st->spiceTextDirty = true;
      st->statusMsg = addRes.description;
    }
  }

  ImGui::Render();
  const float clearCol[4] = {0.94f, 0.95f, 0.96f, 1.0f};
  st->pd3dContext->OMSetRenderTargets(1, &st->pMainRtv, nullptr);
  st->pd3dContext->ClearRenderTargetView(st->pMainRtv, clearCol);
  ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
  st->pSwapChain->Present(syncInterval, 0);

  // Run modal file dialogs outside the ImGui frame so WM_TIMER cannot re-enter
  if (syncInterval != 0)
    runPendingFileDialogs(st);
}

} // namespace

void showCircuitStudioDialog(HWND parent, HINSTANCE hInst,
                             CircuitSimulator *sim, IMcuEngine *engine,
                             BridgeManager *bridge, BopProject *project,
                             NgspiceBackend *ngspice, KeyboardMatrix *matrix,
                             const std::vector<IMcuEngine *> &extraEngines) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSEXA wc{sizeof(wc),
                   0,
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
  st.extraEngines = extraEngines;
  st.bridge = bridge;
  st.project = project;
  st.ngspice = ngspice;
  st.matrix = matrix;
  std::string mcuId =
      project ? project->mcuId : (engine ? engine->deviceId() : "");
  if (!mcuId.empty())
    st.ds = McuPinDatabase::getDatasheet(mcuId);
  for (IMcuEngine *ee : extraEngines) {
    if (ee)
      st.extraDatasheets.push_back(
          McuPinDatabase::getDatasheet(ee->deviceId()));
  }

  RECT pr{};
  GetWindowRect(parent, &pr);
  int w = 1160, h = 740;
  EnableWindow(parent, FALSE);
  st.hwnd =
      CreateWindowExA(0, "BopCoreImGuiCircuitWnd", "BopCore - Circuit Studio",
                      WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                      pr.left + ((pr.right - pr.left) - w) / 2,
                      pr.top + ((pr.bottom - pr.top) - h) / 2, w, h, parent,
                      nullptr, hInst, nullptr);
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
  st.imCtx = ImGui::CreateContext();
  ImGui::SetCurrentContext(st.imCtx);
  applyBopCoreLightStyle();
  loadCrispStudioFont(st.hwnd);
  ImGui_ImplWin32_Init(st.hwnd);
  ImGui_ImplDX11_Init(st.pd3dDevice, st.pd3dContext);

  ed::Config cfg;
  cfg.SettingsFile = nullptr;
  cfg.NavigateButtonIndex = 0; // Left-drag on empty canvas pans
  cfg.SelectButtonIndex = 2;   // Middle-drag draws marquee selection
  cfg.DragButtonIndex = 0;     // Left-drag on node moves node
  st.edCtx = ed::CreateEditor(&cfg);

  if (st.ngspice && st.ngspice->init() && st.sim &&
      !st.sim->components().empty()) {
    st.ngspice->loadNetlist(CircuitImporter::exportSpiceNetlist(*st.sim));
  }
  if (st.sim && st.probes.empty()) {
    autoSeedProbes(&st);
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
        std::vector<IMcuEngine *> allEngines;
        std::vector<McuDatasheet> allDs;
        if (st.engine) {
          allEngines.push_back(st.engine);
          allDs.push_back(st.ds);
        }
        for (size_t ei = 0; ei < st.extraEngines.size(); ++ei) {
          if (!st.extraEngines[ei])
            continue;
          allEngines.push_back(st.extraEngines[ei]);
          allDs.push_back(
              ei < st.extraDatasheets.size() ? st.extraDatasheets[ei] : st.ds);
        }
        if (!allEngines.empty()) {
          PinRouter::syncStepMulti(
              allEngines, allDs, *st.sim, st.useNgspice ? st.ngspice : nullptr,
              st.bridge, dt,
              st.project ? st.project->circuit.bindings : emptyB);
        }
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

static bool ensureCircuitClassRegistered(HINSTANCE hInst) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSEXA wc{sizeof(wc),
                   0,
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
  return true;
}

HWND createCircuitStudioChild(HWND parent, HINSTANCE hInst,
                              CircuitSimulator *sim, IMcuEngine *engine,
                              BridgeManager *bridge, BopProject *project,
                              NgspiceBackend *ngspice, KeyboardMatrix *matrix,
                              const std::vector<IMcuEngine *> &extraEngines) {
  ensureCircuitClassRegistered(hInst);
  auto *st = new CktStudioState();
  st->isEmbeddedChild = true;
  st->sim = sim;
  st->engine = engine;
  st->extraEngines = extraEngines;
  st->bridge = bridge;
  st->project = project;
  st->ngspice = ngspice;
  st->matrix = matrix;
  std::string mcuId =
      project ? project->mcuId : (engine ? engine->deviceId() : "");
  if (!mcuId.empty())
    st->ds = McuPinDatabase::getDatasheet(mcuId);
  for (IMcuEngine *ee : extraEngines) {
    if (ee)
      st->extraDatasheets.push_back(
          McuPinDatabase::getDatasheet(ee->deviceId()));
  }

  st->hwnd = CreateWindowExA(0, "BopCoreImGuiCircuitWnd", "",
                             WS_CHILD | WS_VISIBLE | WS_BORDER |
                                 WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                             0, 0, 400, 400, parent, nullptr, hInst, nullptr);
  if (!st->hwnd) {
    delete st;
    return nullptr;
  }
  SetWindowLongPtrA(st->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

  if (!createDeviceD3D(st)) {
    cleanupDeviceD3D(st);
    DestroyWindow(st->hwnd);
    delete st;
    return nullptr;
  }

  IMGUI_CHECKVERSION();
  st->imCtx = ImGui::CreateContext();
  ImGui::SetCurrentContext(st->imCtx);
  applyBopCoreLightStyle();
  loadCrispStudioFont(st->hwnd);
  ImGui_ImplWin32_Init(st->hwnd);
  ImGui_ImplDX11_Init(st->pd3dDevice, st->pd3dContext);

  ed::Config cfg;
  cfg.SettingsFile = nullptr;
  cfg.NavigateButtonIndex = 0; // Left-drag on empty canvas pans
  cfg.SelectButtonIndex = 2;   // Middle-drag draws marquee selection
  cfg.DragButtonIndex = 0;     // Left-drag on node moves node
  st->edCtx = ed::CreateEditor(&cfg);

  if (st->ngspice && st->ngspice->init() && st->sim &&
      !st->sim->components().empty()) {
    st->ngspice->loadNetlist(CircuitImporter::exportSpiceNetlist(*st->sim));
  }
  if (st->sim && st->probes.empty()) {
    autoSeedProbes(st);
  }
  return st->hwnd;
}

void tickCircuitStudioChild(HWND hwnd, double dtSeconds) {
  if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd))
    return;
  auto *st = reinterpret_cast<CktStudioState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  if (!st || !st->imCtx || !st->pd3dDevice || st->inRender)
    return;

  ImGui::SetCurrentContext(st->imCtx);
  if (st->simRunning && dtSeconds > 0.0) {
    double dt = std::min(0.05, dtSeconds);
    if (st->matrix && st->project && st->project->hidMatrix.enabled &&
        st->engine) {
      st->matrix->pollHostKeyboard();
      st->matrix->applyMatrixSignalsToMcu(st->engine);
    }
    if (st->sim) {
      std::vector<PinBinding> emptyB;
      std::vector<IMcuEngine *> allEngines;
      std::vector<McuDatasheet> allDs;
      if (st->engine) {
        allEngines.push_back(st->engine);
        allDs.push_back(st->ds);
      }
      for (size_t ei = 0; ei < st->extraEngines.size(); ++ei) {
        if (!st->extraEngines[ei])
          continue;
        allEngines.push_back(st->extraEngines[ei]);
        allDs.push_back(
            ei < st->extraDatasheets.size() ? st->extraDatasheets[ei] : st->ds);
      }
      if (!allEngines.empty()) {
        PinRouter::syncStepMulti(
            allEngines, allDs, *st->sim, st->useNgspice ? st->ngspice : nullptr,
            st->bridge, dt,
            st->project ? st->project->circuit.bindings : emptyB);
      }
    }
  }
  renderStudioFrame(st);
}

void syncCircuitStudioEngines(HWND hwnd, IMcuEngine *engine,
                              const std::vector<IMcuEngine *> &extraEngines) {
  if (!hwnd || !IsWindow(hwnd))
    return;
  auto *st = reinterpret_cast<CktStudioState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  if (!st)
    return;
  st->engine = engine;
  st->extraEngines = extraEngines;
  st->ds = engine ? McuPinDatabase::getDatasheet(engine->deviceId())
                  : McuDatasheet{};
  st->extraDatasheets.clear();
  for (IMcuEngine *ee : extraEngines) {
    if (ee)
      st->extraDatasheets.push_back(
          McuPinDatabase::getDatasheet(ee->deviceId()));
  }
}

void destroyCircuitStudioChild(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd))
    return;
  auto *st = reinterpret_cast<CktStudioState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  if (!st)
    return;
  if (st->project && st->sim) {
    st->project->circuit.bopcktJson = st->sim->toJson();
    st->project->circuit.spiceNetlist = CircuitImporter::exportSpiceNetlist(
        *st->sim, st->project->circuit.bindings);
  }
  if (st->imCtx)
    ImGui::SetCurrentContext(st->imCtx);
  if (st->edCtx) {
    ed::DestroyEditor(st->edCtx);
    st->edCtx = nullptr;
  }
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  if (st->imCtx) {
    ImGui::DestroyContext(st->imCtx);
    st->imCtx = nullptr;
  }
  cleanupDeviceD3D(st);
  SetWindowLongPtrA(hwnd, GWLP_USERDATA, 0);
  DestroyWindow(hwnd);
  delete st;
}

} // namespace bopcore
