#define WIN32_LEAN_AND_MEAN
#include <shlobj.h>
#include <windows.h>

#include "ngspice_backend.h"
#define XSPICE
#include "../../third_party/include/sharedspice.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

namespace bopcore {

namespace {

std::string toLowerNg(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

std::string getExeDirNg() {
  char buf[MAX_PATH]{};
  GetModuleFileNameA(nullptr, buf, MAX_PATH);
  std::string p(buf);
  size_t sl = p.find_last_of("\\/");
  return (sl != std::string::npos) ? p.substr(0, sl) : ".";
}

bool fileExistsNg(const std::string &p) {
  DWORD a = GetFileAttributesA(p.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

using FnInit = int (*)(SendChar *, SendStat *, ControlledExit *, SendData *,
                       SendInitData *, BGThreadRunning *, void *);
using FnInitSync = int (*)(GetVSRCData *, GetISRCData *, GetSyncData *, int *,
                           void *);
using FnCmd = int (*)(char *);
using FnCirc = int (*)(char **);
using FnCurPlot = char *(*)();
using FnGetVec = pvector_info (*)(char *);
using FnCmPath = char *(*)(const char *);

} // namespace

NgspiceBackend::NgspiceBackend() = default;

NgspiceBackend::~NgspiceBackend() {
  if (hDll_) {
    if (initialized_ && fnCommand_) {
      initialized_ = false;
      hasValidNetlist_ = false;
      reinterpret_cast<FnCmd>(fnCommand_)(const_cast<char *>("quit"));
    }
    FreeLibrary(reinterpret_cast<HMODULE>(hDll_));
    hDll_ = nullptr;
  }
}

std::string NgspiceBackend::findNgspiceDll() {
  std::string exeDir = getExeDirNg();
  const std::string rel = "ngspice\\Spice64_dll\\dll-vs\\ngspice.dll";
  std::vector<std::string> cands = {exeDir + "\\Toolchains\\" + rel,
                                    exeDir + "\\ngspice.dll",
                                    "build\\toolchains\\" + rel, "ngspice.dll"};
  char appBuf[MAX_PATH]{};
  if (SUCCEEDED(
          SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appBuf))) {
    cands.push_back(std::string(appBuf) +
                    "\\bopcello\\BopCore\\packs\\toolchains\\" + rel);
  }
  for (const auto &c : cands) {
    if (fileExistsNg(c)) {
      char full[MAX_PATH]{};
      DWORD n = GetFullPathNameA(c.c_str(), MAX_PATH, full, nullptr);
      return (n > 0 && n < MAX_PATH) ? std::string(full) : c;
    }
  }
  char pathBuf[MAX_PATH]{};
  DWORD n =
      SearchPathA(nullptr, "ngspice.dll", nullptr, MAX_PATH, pathBuf, nullptr);
  if (n > 0 && n < MAX_PATH)
    return std::string(pathBuf);
  return "";
}

std::string NgspiceBackend::probeStatus() {
  std::string dll = findNgspiceDll();
  if (dll.empty()) {
    return "ngspice.dll not found (using built-in MNA fallback; run "
           "scripts\\fetch_toolchains.ps1 to enable ngspice + XSPICE).";
  }
  return "ngspice + XSPICE ready: " + dll;
}

int NgspiceBackend::cbSendChar(char *msg, int, void *user) {
  auto *self = static_cast<NgspiceBackend *>(user);
  if (self && msg) {
    if (self->logBuf_.size() > 8192)
      self->logBuf_.erase(0, 4096);
    self->logBuf_ += msg;
    self->logBuf_ += "\n";
  }
  return 0;
}

int NgspiceBackend::cbSendStat(char *, int, void *) { return 0; }
int NgspiceBackend::cbExit(int, bool, bool, int, void *) { return 0; }

bool hasSpiceDeviceLines(const std::vector<std::string> &lines) {
  for (const auto &ln : lines) {
    size_t i = 0;
    while (i < ln.size() && std::isspace(static_cast<unsigned char>(ln[i])))
      ++i;
    if (i >= ln.size())
      continue;
    char ch = ln[i];
    if (ch == '*' || ch == '.' || ch == '+')
      continue;
    return true;
  }
  return false;
}

bool isValidSpiceName(const std::string &s) {
  if (s.empty())
    return false;
  for (unsigned char c : s) {
    if (!std::isalnum(c) && c != '_' && c != '.')
      return false;
  }
  return true;
}

int NgspiceBackend::cbSendData(void *vecsPtr, int, int, void *user) {
  auto *self = static_cast<NgspiceBackend *>(user);
  auto *vecs = static_cast<pvecvaluesall>(vecsPtr);
  if (!self || !vecs || !vecs->vecsa || vecs->veccount <= 0)
    return 0;
  for (int i = 0; i < vecs->veccount; ++i) {
    pvecvalues v = vecs->vecsa[i];
    if (!v || !v->name)
      continue;
    self->latestNodes_[toLowerNg(v->name)] = v->creal;
  }
  return 0;
}

int NgspiceBackend::cbSendInitData(void *, int, void *) { return 0; }
int NgspiceBackend::cbBgRunning(bool, int, void *) { return 0; }

int NgspiceBackend::cbGetVsrcData(double *volts, double, char *node, int,
                                  void *user) {
  auto *self = static_cast<NgspiceBackend *>(user);
  if (!self || !volts || !node)
    return 0;
  std::string key = toLowerNg(node);
  auto it = self->extSources_.find(key);
  if (it != self->extSources_.end()) {
    *volts = it->second;
  } else {
    *volts = 0.0;
  }
  return 0;
}

bool NgspiceBackend::init() {
  if (initialized_)
    return true;
  dllPath_ = findNgspiceDll();
  if (dllPath_.empty())
    return false;

  size_t sl = dllPath_.find_last_of("\\/");
  std::string dllDir = (sl != std::string::npos) ? dllPath_.substr(0, sl) : ".";
  SetDllDirectoryA(dllDir.c_str());
  HMODULE mod = LoadLibraryA(dllPath_.c_str());
  SetDllDirectoryA(nullptr);
  if (!mod) {
    logBuf_ = "LoadLibrary failed for: " + dllPath_;
    return false;
  }
  hDll_ = mod;
  loaded_ = true;

  fnInit_ = reinterpret_cast<void *>(GetProcAddress(mod, "ngSpice_Init"));
  fnInitSync_ =
      reinterpret_cast<void *>(GetProcAddress(mod, "ngSpice_Init_Sync"));
  fnCommand_ = reinterpret_cast<void *>(GetProcAddress(mod, "ngSpice_Command"));
  fnCirc_ = reinterpret_cast<void *>(GetProcAddress(mod, "ngSpice_Circ"));
  fnCurPlot_ = reinterpret_cast<void *>(GetProcAddress(mod, "ngSpice_CurPlot"));
  fnGetVec_ = reinterpret_cast<void *>(GetProcAddress(mod, "ngGet_Vec_Info"));
  fnCmPath_ = reinterpret_cast<void *>(GetProcAddress(mod, "ngCM_Input_Path"));

  if (!fnInit_ || !fnCommand_ || !fnCirc_) {
    logBuf_ = "Missing ngSpice exports in DLL.";
    return false;
  }

  int rc = reinterpret_cast<FnInit>(fnInit_)(
      cbSendChar, cbSendStat, cbExit, reinterpret_cast<SendData *>(cbSendData),
      reinterpret_cast<SendInitData *>(cbSendInitData), cbBgRunning, this);
  if (rc != 0) {
    logBuf_ = "ngSpice_Init returned error.";
    return false;
  }
  if (fnInitSync_) {
    int ident = 0;
    reinterpret_cast<FnInitSync>(fnInitSync_)(cbGetVsrcData, nullptr, nullptr,
                                              &ident, this);
  }

  // Load XSPICE codemodels if present beside Spice64_dll\lib\ngspice
  size_t dllVs = dllDir.rfind("dll-vs");
  if (dllVs != std::string::npos) {
    std::string libNg = dllDir.substr(0, dllVs) + "lib\\ngspice";
    if (GetFileAttributesA(libNg.c_str()) != INVALID_FILE_ATTRIBUTES) {
      if (fnCmPath_)
        reinterpret_cast<FnCmPath>(fnCmPath_)(libNg.c_str());
      const char *cms[] = {"analog.cm", "digital.cm", "xtradev.cm",
                           "xtraevt.cm", "table.cm"};
      for (const char *cm : cms) {
        std::string cmPath = libNg + "\\" + cm;
        if (fileExistsNg(cmPath)) {
          std::string cmd = "codemodel " + cmPath;
          reinterpret_cast<FnCmd>(fnCommand_)(const_cast<char *>(cmd.c_str()));
        }
      }
    }
  }

  initialized_ = true;
  return true;
}

bool NgspiceBackend::loadNetlist(const std::string &spiceText) {
  if (!init())
    return false;
  logBuf_.clear();
  latestNodes_.clear();
  simTime_ = 0.0;
  hasValidNetlist_ = false;
  lastLoadedNetlist_ = spiceText;

  std::vector<std::string> lines;
  std::istringstream ss(spiceText);
  std::string ln;
  while (std::getline(ss, ln)) {
    while (!ln.empty() && (ln.back() == '\r' || ln.back() == ' '))
      ln.pop_back();
    if (!ln.empty())
      lines.push_back(ln);
  }
  // Never pass an empty or model-only circuit to ngspice.dll:
  // ngSpice_Circ returns 0 on it, and a subsequent "op" access-violates inside
  // ngspice.dll.
  if (lines.empty() || !hasSpiceDeviceLines(lines)) {
    logBuf_ = "No circuit elements to simulate in ngspice.";
    return false;
  }

  reinterpret_cast<FnCmd>(fnCommand_)(const_cast<char *>("destroy all"));

  std::vector<char *> ptrs;
  ptrs.reserve(lines.size() + 1);
  for (auto &s : lines)
    ptrs.push_back(&s[0]);
  ptrs.push_back(nullptr);

  int rc = reinterpret_cast<FnCirc>(fnCirc_)(ptrs.data());
  if (rc == 0) {
    hasValidNetlist_ = true;
    return true;
  }
  return false;
}

bool NgspiceBackend::ensureNetlistLoaded(const std::string &spiceText) {
  if (initialized_ && spiceText == lastLoadedNetlist_)
    return hasValidNetlist_;
  return loadNetlist(spiceText);
}

bool NgspiceBackend::runCommand(const std::string &cmd) {
  if (!init() || !fnCommand_)
    return false;
  std::string low = toLowerNg(cmd);
  if (!hasValidNetlist_ &&
      (low.rfind("op", 0) == 0 || low.rfind("tran", 0) == 0 ||
       low.rfind("ac", 0) == 0 || low.rfind("dc", 0) == 0 ||
       low.rfind("run", 0) == 0)) {
    logBuf_ = "Load a valid circuit netlist before running analysis.";
    return false;
  }
  std::string mutableCmd = cmd;
  int rc = reinterpret_cast<FnCmd>(fnCommand_)(&mutableCmd[0]);
  return rc == 0;
}

void NgspiceBackend::setSourceVoltage(const std::string &sourceName,
                                      double volts) {
  std::string key = toLowerNg(sourceName);
  if (!isValidSpiceName(key))
    return;
  extSources_[key] = volts;
  if (initialized_ && hasValidNetlist_ && fnCommand_) {
    char cmd[128]{};
    std::snprintf(cmd, sizeof(cmd), "alter %s = %.4f", key.c_str(), volts);
    reinterpret_cast<FnCmd>(fnCommand_)(cmd);
  }
}

bool NgspiceBackend::solveStep(
    double dtSeconds,
    std::unordered_map<std::string, double> &outNodeVoltages) {
  if (!initialized_ || !hasValidNetlist_ || !fnCommand_)
    return false;
  latestNodes_.clear();
  simTime_ += std::max(1e-6, dtSeconds);

  // Run DC operating point (or short transient) to capture settled
  // analog+digital voltages
  int rc = reinterpret_cast<FnCmd>(fnCommand_)(const_cast<char *>("op"));
  if (rc != 0)
    return false;

  if (fnGetVec_ && fnCurPlot_) {
    // Also ensure we retrieve vectors if SendData didn't populate all
    for (auto &kv : latestNodes_) {
      outNodeVoltages[kv.first] = kv.second;
    }
  }
  outNodeVoltages = latestNodes_;
  return !outNodeVoltages.empty();
}

bool NgspiceBackend::runTransient(
    double tStep, double tStop, double tStart, std::vector<double> &outTime,
    const std::vector<std::string> &requestedVecs,
    std::unordered_map<std::string, std::vector<double>> &outVecs) {
  outTime.clear();
  outVecs.clear();
  if (!initialized_ || !hasValidNetlist_ || !fnCommand_ || !fnGetVec_)
    return false;
  if (tStop <= 0.0 || tStep <= 0.0 || tStart < 0.0 || tStart >= tStop)
    return false;

  char cmd[256]{};
  std::snprintf(cmd, sizeof(cmd), "tran %.12g %.12g %.12g %.12g", tStep, tStop,
                tStart, tStep);
  int rc = reinterpret_cast<FnCmd>(fnCommand_)(cmd);
  if (rc != 0)
    return false;

  auto getVec = reinterpret_cast<FnGetVec>(fnGetVec_);
  pvector_info tInfo = getVec(const_cast<char *>("time"));
  if (!tInfo || !tInfo->v_realdata || tInfo->v_length <= 0)
    return false;

  outTime.assign(tInfo->v_realdata, tInfo->v_realdata + tInfo->v_length);
  for (const auto &vName : requestedVecs) {
    std::string low = toLowerNg(vName);
    pvector_info vInfo = getVec(const_cast<char *>(low.c_str()));
    if (!vInfo && low.rfind("v(", 0) == 0 && low.back() == ')') {
      std::string bare = low.substr(2, low.size() - 3);
      vInfo = getVec(const_cast<char *>(bare.c_str()));
    }
    if (vInfo && vInfo->v_realdata && vInfo->v_length > 0) {
      outVecs[vName].assign(vInfo->v_realdata,
                            vInfo->v_realdata + vInfo->v_length);
    }
  }
  return !outTime.empty();
}

} // namespace bopcore
