#pragma once
#include <string>
#include <unordered_map>
#include <vector>

namespace bopcore {

class NgspiceBackend {
public:
    NgspiceBackend();
    ~NgspiceBackend();

    NgspiceBackend(const NgspiceBackend&) = delete;
    NgspiceBackend& operator=(const NgspiceBackend&) = delete;

    bool init();
    bool isAvailable() const { return loaded_ && initialized_; }
    std::string dllPath() const { return dllPath_; }
    std::string lastLog() const { return logBuf_; }

    // Loads a SPICE netlist (returns true if ngspice accepted it)
    bool loadNetlist(const std::string& spiceText);

    // Reloads the netlist only if spiceText changed since the last load
    bool ensureNetlistLoaded(const std::string& spiceText);

    // Executes an arbitrary ngspice interactive command (e.g. "op", "tran 100u 20m", "print all")
    bool runCommand(const std::string& cmd);
    void clearLog() { logBuf_.clear(); }

    // Sets a voltage source value (e.g. "v_p0.16" or "vmcu_16") before solving
    void setSourceVoltage(const std::string& sourceName, double volts);

    // Executes an operating-point or short transient solve and fills node voltages ("v(n1)" -> volts)
    bool solveStep(double dtSeconds, std::unordered_map<std::string, double>& outNodeVoltages);

    // Executes a high-resolution transient simulation ("tran <tStep> <tStop> <tStart> <tStep>")
    // and extracts the time vector plus any requested SPICE vectors (e.g. "v(n1)", "v(n2)").
    bool runTransient(double tStep, double tStop, double tStart,
                      std::vector<double>& outTime,
                      const std::vector<std::string>& requestedVecs,
                      std::unordered_map<std::string, std::vector<double>>& outVecs);

    const std::unordered_map<std::string, double>& latestNodes() const { return latestNodes_; }

    static std::string findNgspiceDll();
    static std::string probeStatus();

private:
    void* hDll_ = nullptr;
    bool loaded_ = false;
    bool initialized_ = false;
    bool hasValidNetlist_ = false;
    std::string dllPath_;
    std::string logBuf_;
    std::string lastLoadedNetlist_;
    double simTime_ = 0.0;
    std::unordered_map<std::string, double> extSources_;
    std::unordered_map<std::string, double> latestNodes_;

    // Function pointers into ngspice.dll
    void* fnInit_ = nullptr;
    void* fnInitSync_ = nullptr;
    void* fnCommand_ = nullptr;
    void* fnCirc_ = nullptr;
    void* fnCurPlot_ = nullptr;
    void* fnGetVec_ = nullptr;
    void* fnCmPath_ = nullptr;

    static int cbSendChar(char* msg, int id, void* user);
    static int cbSendStat(char* msg, int id, void* user);
    static int cbExit(int status, bool immediate, bool quitexit, int id, void* user);
    static int cbSendData(void* vecs, int count, int id, void* user);
    static int cbSendInitData(void* vecs, int id, void* user);
    static int cbBgRunning(bool running, int id, void* user);
    static int cbGetVsrcData(double* volts, double time, char* node, int id, void* user);
};

} // namespace bopcore

