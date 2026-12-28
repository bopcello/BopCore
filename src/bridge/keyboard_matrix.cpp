#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "keyboard_matrix.h"
#include "../core/pin_router.h"

#include <algorithm>
#include <sstream>

namespace bopcore {

KeyboardMatrix::KeyboardMatrix() {
    cfg_ = createDefault4x4Preset("lpc2148");
    pressed_.assign(static_cast<size_t>(cfg_.rows * cfg_.cols), false);
    virtualPressed_.assign(static_cast<size_t>(cfg_.rows * cfg_.cols), false);
}

ProjectHidMatrix KeyboardMatrix::createDefault4x4Preset(const std::string& mcuId) {
    McuDatasheet ds = McuPinDatabase::getDatasheet(mcuId);
    ProjectHidMatrix m;
    m.enabled = false;
    m.rows = 4;
    m.cols = 4;
    m.diodeDir = "COL2ROW";
    m.activeLow = true;

    auto gp = ds.gpioPins();
    for (int r = 0; r < 4; ++r) {
        m.rowPins.push_back(static_cast<size_t>(r) < gp.size() ? gp[static_cast<size_t>(r)]->name : ("GPIO" + std::to_string(r)));
    }
    for (int c = 0; c < 4; ++c) {
        size_t idx = static_cast<size_t>(4 + c);
        m.colPins.push_back(idx < gp.size() ? gp[idx]->name : ("GPIO" + std::to_string(4 + c)));
    }

    const char* labels[4][4] = {
        {"1", "2", "3", "A"},
        {"4", "5", "6", "B"},
        {"7", "8", "9", "C"},
        {"*", "0", "#", "D"}
    };
    const int vks[4][4] = {
        {'1', '2', '3', 'A'},
        {'4', '5', '6', 'B'},
        {'7', '8', '9', 'C'},
        {'Q', '0', 'E', 'D'}
    };
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            m.keys.push_back({r, c, labels[r][c], vks[r][c]});
        }
    }
    return m;
}

void KeyboardMatrix::configure(const ProjectHidMatrix& cfg, const McuDatasheet& ds) {
    cfg_ = cfg;
    cfg_.rows = std::clamp(cfg_.rows, 1, 16);
    cfg_.cols = std::clamp(cfg_.cols, 1, 24);
    pressed_.assign(static_cast<size_t>(cfg_.rows * cfg_.cols), false);
    virtualPressed_.assign(static_cast<size_t>(cfg_.rows * cfg_.cols), false);

    rowGpio_.clear();
    colGpio_.clear();
    for (const auto& rp : cfg_.rowPins) {
        rowGpio_.push_back(PinRouter::resolvePinToken(rp, ds));
    }
    for (const auto& cp : cfg_.colPins) {
        colGpio_.push_back(PinRouter::resolvePinToken(cp, ds));
    }
}

void KeyboardMatrix::pollHostKeyboard() {
    if (!cfg_.enabled) return;
    std::fill(pressed_.begin(), pressed_.end(), false);
    for (size_t i = 0; i < virtualPressed_.size(); ++i) {
        if (virtualPressed_[i]) pressed_[i] = true;
    }
    for (const auto& k : cfg_.keys) {
        if (k.row < 0 || k.row >= cfg_.rows || k.col < 0 || k.col >= cfg_.cols) continue;
        if (k.hostVk > 0 && (GetAsyncKeyState(k.hostVk) & 0x8000)) {
            pressed_[static_cast<size_t>(k.row * cfg_.cols + k.col)] = true;
        }
    }
}

void KeyboardMatrix::setKeyPressed(int row, int col, bool pressed) {
    if (row < 0 || row >= cfg_.rows || col < 0 || col >= cfg_.cols) return;
    size_t idx = static_cast<size_t>(row * cfg_.cols + col);
    if (idx < virtualPressed_.size()) {
        virtualPressed_[idx] = pressed;
        pressed_[idx] = pressed;
    }
}

bool KeyboardMatrix::isKeyPressed(int row, int col) const {
    if (row < 0 || row >= cfg_.rows || col < 0 || col >= cfg_.cols) return false;
    size_t idx = static_cast<size_t>(row * cfg_.cols + col);
    return idx < pressed_.size() ? pressed_[idx] : false;
}

void KeyboardMatrix::clearAllKeys() {
    std::fill(pressed_.begin(), pressed_.end(), false);
    std::fill(virtualPressed_.begin(), virtualPressed_.end(), false);
}

void KeyboardMatrix::applyMatrixSignalsToMcu(IMcuEngine* engine) {
    if (!cfg_.enabled || !engine) return;

    uint64_t outMask = engine->readGpioOutputMask();
    uint64_t dirMask = engine->readGpioDirMask();

    std::vector<bool> rowState(rowGpio_.size(), cfg_.activeLow);
    std::vector<bool> colState(colGpio_.size(), cfg_.activeLow);

    // Determine actively driven output pins from MCU
    std::vector<bool> rowIsOut(rowGpio_.size(), false);
    std::vector<bool> colIsOut(colGpio_.size(), false);
    for (size_t r = 0; r < rowGpio_.size(); ++r) {
        int gp = rowGpio_[r];
        if (gp >= 0 && gp < 64) {
            rowIsOut[r] = ((dirMask >> gp) & 1ULL) != 0;
            if (rowIsOut[r]) rowState[r] = ((outMask >> gp) & 1ULL) != 0;
        }
    }
    for (size_t c = 0; c < colGpio_.size(); ++c) {
        int gp = colGpio_[c];
        if (gp >= 0 && gp < 64) {
            colIsOut[c] = ((dirMask >> gp) & 1ULL) != 0;
            if (colIsOut[c]) colState[c] = ((outMask >> gp) & 1ULL) != 0;
        }
    }

    // Solve electrical conduction across closed switches + optional matrix diodes
    bool diodeCol2Row = (cfg_.diodeDir == "COL2ROW");
    bool diodeRow2Col = (cfg_.diodeDir == "ROW2COL");
    bool noDiode = (cfg_.diodeDir == "NONE");

    for (int pass = 0; pass < 2; ++pass) {
        for (int r = 0; r < cfg_.rows && r < static_cast<int>(rowGpio_.size()); ++r) {
            for (int c = 0; c < cfg_.cols && c < static_cast<int>(colGpio_.size()); ++c) {
                if (!pressed_[static_cast<size_t>(r * cfg_.cols + c)]) continue;

                // Active-low scan: row driven LOW pulls col LOW (when COL2ROW or NONE)
                if (cfg_.activeLow) {
                    if ((diodeCol2Row || noDiode) && !rowState[r] && !colIsOut[c]) {
                        colState[c] = false;
                    }
                    if ((diodeRow2Col || noDiode) && !colState[c] && !rowIsOut[r]) {
                        rowState[r] = false;
                    }
                } else {
                    // Active-high scan: row driven HIGH pulls col HIGH
                    if ((diodeRow2Col || noDiode) && rowState[r] && !colIsOut[c]) {
                        colState[c] = true;
                    }
                    if ((diodeCol2Row || noDiode) && colState[c] && !rowIsOut[r]) {
                        rowState[r] = true;
                    }
                }
            }
        }
    }

    uint64_t drivenMask = 0ULL;
    uint64_t extHighMask = 0ULL;
    for (size_t r = 0; r < rowGpio_.size(); ++r) {
        int gp = rowGpio_[r];
        if (gp >= 0 && gp < 64 && !rowIsOut[r]) {
            drivenMask |= (1ULL << gp);
            if (rowState[r]) extHighMask |= (1ULL << gp);
        }
    }
    for (size_t c = 0; c < colGpio_.size(); ++c) {
        int gp = colGpio_[c];
        if (gp >= 0 && gp < 64 && !colIsOut[c]) {
            drivenMask |= (1ULL << gp);
            if (colState[c]) extHighMask |= (1ULL << gp);
        }
    }

    lastDrivenMask_ = drivenMask;
    lastInputHighMask_ = extHighMask;
    if (drivenMask != 0ULL) {
        engine->writeGpioInputMask(extHighMask, drivenMask);
    }
}

std::string KeyboardMatrix::toSpiceNetlist() const {
    std::ostringstream ss;
    ss << "* BopCore Keyboard Matrix (" << cfg_.rows << "x" << cfg_.cols << ", " << cfg_.diodeDir << ")\n";
    for (int r = 0; r < cfg_.rows; ++r) {
        for (int c = 0; c < cfg_.cols; ++c) {
            bool closed = isKeyPressed(r, c);
            std::string rn = (static_cast<size_t>(r) < cfg_.rowPins.size()) ? cfg_.rowPins[r] : ("ROW" + std::to_string(r));
            std::string cn = (static_cast<size_t>(c) < cfg_.colPins.size()) ? cfg_.colPins[c] : ("COL" + std::to_string(c));
            double rval = closed ? 0.05 : 1e9;
            if (cfg_.diodeDir == "NONE") {
                ss << "RSW_" << r << "_" << c << " " << rn << " " << cn << " " << rval << "\n";
            } else {
                std::string mid = "KMID_" + std::to_string(r) + "_" + std::to_string(c);
                ss << "RSW_" << r << "_" << c << " " << rn << " " << mid << " " << rval << "\n";
                if (cfg_.diodeDir == "COL2ROW") {
                    ss << "D_" << r << "_" << c << " " << cn << " " << mid << " BOPC_MAT_D\n";
                } else {
                    ss << "D_" << r << "_" << c << " " << mid << " " << cn << " BOPC_MAT_D\n";
                }
            }
        }
    }
    ss << ".model BOPC_MAT_D D(IS=1e-14 N=1.2)\n";
    return ss.str();
}

} // namespace bopcore

