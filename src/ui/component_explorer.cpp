#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "component_explorer.h"
#include "../circuit/circuit_units.h"
#include "../../third_party/imgui/imgui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace bopcore {

namespace {

std::string toLowerEx(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool containsEx(const std::string &hay, const std::string &needle) {
    if (needle.empty()) return true;
    return toLowerEx(hay).find(toLowerEx(needle)) != std::string::npos;
}

std::string formatOptVal(const std::optional<double> &v, const char *fmt = "%.4g") {
    if (!v.has_value()) return "-";
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), fmt, *v);
    return buf;
}

std::string formatSpecValue(const DbSpecification &sp) {
    std::string out;
    if (sp.minValue.has_value() && sp.maxValue.has_value()) {
        out = formatOptVal(sp.minValue) + " .. " + formatOptVal(sp.maxValue);
    } else if (sp.valueNum.has_value()) {
        out = formatOptVal(sp.valueNum);
    } else if (sp.minValue.has_value()) {
        out = ">= " + formatOptVal(sp.minValue);
    } else if (sp.maxValue.has_value()) {
        out = "<= " + formatOptVal(sp.maxValue);
    } else {
        out = "-";
    }
    if (!sp.unit.empty()) out += " " + sp.unit;
    return out;
}

std::string formatPinLimitValue(const DbPinLimit &pl) {
    std::string out;
    if (pl.minValue.has_value() && pl.maxValue.has_value()) {
        out = formatOptVal(pl.minValue) + " .. " + formatOptVal(pl.maxValue);
    } else if (pl.valueNum.has_value()) {
        out = formatOptVal(pl.valueNum);
    } else if (pl.minValue.has_value()) {
        out = ">= " + formatOptVal(pl.minValue);
    } else if (pl.maxValue.has_value()) {
        out = "<= " + formatOptVal(pl.maxValue);
    } else {
        out = "-";
    }
    if (!pl.unit.empty()) out += " " + pl.unit;
    return out;
}

void drawBadge(const char *label, const ImVec4 &bg, const ImVec4 &fg = ImVec4(1, 1, 1, 1)) {
    ImGui::PushStyleColor(ImGuiCol_Button, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, bg);
    ImGui::PushStyleColor(ImGuiCol_Text, fg);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 1.5f));
    ImGui::SmallButton(label);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(4);
}

void drawKpiCard(const char *title, const std::string &value, const char *sub = nullptr,
                 const ImVec4 &accent = ImVec4(0.18f, 0.45f, 0.80f, 1.0f)) {
    ImGui::BeginChild(title, ImVec2(0, sub ? 66.0f : 54.0f), true, ImGuiWindowFlags_NoScrollbar);
    ImGui::TextDisabled("%s", title);
    ImGui::PushStyleColor(ImGuiCol_Text, accent);
    ImGui::TextUnformatted(value.c_str());
    ImGui::PopStyleColor();
    if (sub && sub[0]) {
        ImGui::TextDisabled("%s", sub);
    }
    ImGui::EndChild();
}

void loadVariantDetails(ComponentExplorerState &st, const std::string &variantId) {
    auto &db = ComponentDatabase::instance();
    st.selectedVariantId = variantId;
    st.selectedSpecIndex = -1;
    st.selectedSpecs = db.getSpecifications(variantId);
    st.selectedPins = db.getPackagePins(variantId);
    st.selectedPinLimits = db.getPinLimits(variantId);
    st.selectedThermalNet = db.getThermalNetworks(variantId);
    st.selectedThermalTransient = db.getThermalTransients(variantId, 200);
    st.selectedDerating = db.getDeratingPoints(variantId);
    st.selectedSoa = db.getSoaPoints(variantId);
    auto v = db.getVariantById(variantId);
    if (!v.sourceId.empty()) {
        st.selectedSource = db.getDatasheetSource(v.sourceId);
    } else {
        st.selectedSource = DbDatasheetSource{};
    }
    st.selectedSuitability = db.getSimulationSuitability(variantId, st.selectedPart.name);
}

void selectPart(ComponentExplorerState &st, const DbPartSummary &part) {
    auto &db = ComponentDatabase::instance();
    st.hasSelection = true;
    st.selectedPart = part;
    st.selectedSpecIndex = -1;
    st.selectedVariants.clear();
    st.selectedSpecs.clear();
    st.selectedPins.clear();
    st.selectedPinLimits.clear();
    st.selectedThermalNet.clear();
    st.selectedThermalTransient.clear();
    st.selectedDerating.clear();
    st.selectedSoa.clear();
    st.selectedSource = DbDatasheetSource{};
    st.selectedKicadPins.clear();
    st.selectedSpice = DbSpiceModel{};
    st.selectedSuitability = DbSimulationSuitability{};
    st.selectedVariantId.clear();

    if (part.isCore) {
        // Initialize configurable model defaults
        st.genericEdit = ConfigurableModelParams{};
        double defVal = part.defaultValue > 0.0 ? part.defaultValue : 10000.0;
        if (part.mnaClass == "resistor") st.genericEdit.resistanceOhm = defVal;
        else if (part.mnaClass == "capacitor") st.genericEdit.capacitanceF = defVal;
        else if (part.mnaClass == "inductor") st.genericEdit.inductanceH = defVal;
        std::snprintf(st.genericValueStr, sizeof(st.genericValueStr), "%s",
                      formatEngineeringInput(defVal).c_str());
        return;
    }

    // Physical / Manufacturer part
    if (part.sourceTable == "component_variants" && part.partKey.rfind("VAR:", 0) == 0) {
        std::string vid = part.partKey.substr(4);
        auto v = db.getVariantById(vid);
        if (!v.variantId.empty()) {
            st.selectedVariants = db.getVariantsForPart(v.canonicalPartNumber);
            if (st.selectedVariants.empty()) st.selectedVariants.push_back(v);
            loadVariantDetails(st, vid);
        }
    } else {
        st.selectedVariants = db.getVariantsForPart(part.name);
        if (!st.selectedVariants.empty()) {
            loadVariantDetails(st, st.selectedVariants.front().variantId);
        }
    }

    if (part.sourceTable == "spice_models") {
        st.selectedSpice = db.getSpiceModel(part.library, part.name);
    }
    if (!st.selectedSpice.found) {
        st.selectedSpice = db.findSpiceModelByName(part.name);
    }
    if (part.sourceTable == "kicad_symbols") {
        st.selectedKicadPins = db.getKiCadPins(part.library, part.name);
    }
    st.selectedSuitability.hasSpiceModel = st.selectedSpice.found;
}

void pushRecent(ComponentExplorerState &st, const DbPartSummary &part) {
    st.recentlyUsed.erase(
        std::remove_if(st.recentlyUsed.begin(), st.recentlyUsed.end(),
                       [&](const DbPartSummary &r) { return r.partKey == part.partKey; }),
        st.recentlyUsed.end());
    st.recentlyUsed.insert(st.recentlyUsed.begin(), part);
    if (st.recentlyUsed.size() > 12) st.recentlyUsed.resize(12);
}

bool isFavorite(const ComponentExplorerState &st, const std::string &partKey) {
    return std::find(st.favorites.begin(), st.favorites.end(), partKey) != st.favorites.end();
}

void toggleFavorite(ComponentExplorerState &st, const std::string &partKey) {
    auto it = std::find(st.favorites.begin(), st.favorites.end(), partKey);
    if (it != st.favorites.end()) st.favorites.erase(it);
    else st.favorites.push_back(partKey);
}

bool isInCompare(const ComponentExplorerState &st, const std::string &partKey) {
    return std::any_of(st.compareList.begin(), st.compareList.end(),
                       [&](const DbPartSummary &p) { return p.partKey == partKey; });
}

void toggleCompare(ComponentExplorerState &st, const DbPartSummary &part) {
    auto it = std::find_if(st.compareList.begin(), st.compareList.end(),
                           [&](const DbPartSummary &p) { return p.partKey == part.partKey; });
    if (it != st.compareList.end()) {
        st.compareList.erase(it);
    } else if (st.compareList.size() < 4) {
        st.compareList.push_back(part);
    } else {
        st.statusMsg = "Compare supports up to 4 components side by side.";
    }
}

ExplorerAddResult addPartToSimulator(ComponentExplorerState &st, CircuitSimulator *sim,
                                     const DbPartSummary &part,
                                     std::optional<double> overrideValue = std::nullopt,
                                     const std::string &variantId = "") {
    ExplorerAddResult res;
    if (!sim) return res;
    int n = static_cast<int>(sim->components().size());
    int x = 220 + (n % 4) * 145;
    int y = 80 + (n / 4) * 115;

    DbPartSummary toAdd = part;
    if (overrideValue.has_value() && *overrideValue > 0.0) {
        toAdd.defaultValue = *overrideValue;
    }
    int cid = sim->addDatabaseComponent(toAdd, x, y);
    if (cid > 0) {
        for (auto &c : sim->componentsMut()) {
            if (c.id == cid) {
                if (overrideValue.has_value() && *overrideValue > 0.0) {
                    c.value = *overrideValue;
                }
                if (!variantId.empty()) {
                    c.dbPartKey = "VAR:" + variantId;
                    sim->attachDatabaseMetadata(cid, variantId);
                }
                break;
            }
        }
        pushRecent(st, part);
        res.added = true;
        res.compId = cid;
        res.description = "Added " + (part.displayName.empty() ? part.name : part.displayName);
        if (!variantId.empty()) res.description += " [" + variantId + "]";
        st.statusMsg = res.description;
    }
    return res;
}

void ensureInitialized(ComponentExplorerState &st) {
    if (st.initialized) return;
    auto &db = ComponentDatabase::instance();
    st.categories.clear();
    st.categories.push_back("All");
    auto dbCats = db.getCatalogCategories();
    st.categories.insert(st.categories.end(), dbCats.begin(), dbCats.end());
    st.subfamilies = db.getSubfamiliesForCategory("ALL");
    st.allSources = db.getDatasheetSources();
    st.allVerifiedVariants = db.getAllVerifiedVariants();
    st.initialized = true;
    st.lastQueryKey = "__FORCE_REFRESH__";
}

void refreshResultsIfNeeded(ComponentExplorerState &st) {
    std::string cat = (st.selectedCategoryIdx >= 0 &&
                       st.selectedCategoryIdx < static_cast<int>(st.categories.size()))
                          ? st.categories[static_cast<size_t>(st.selectedCategoryIdx)]
                          : "All";
    std::ostringstream key;
    key << st.searchBuf << "|" << static_cast<int>(st.scope) << "|" << cat << "|"
        << st.selectedSubfamily << "|" << st.pkgFilterBuf << "|" << st.hasSpiceOnly << "|"
        << st.verifiedOnlyFilter << "|" << st.useMinVds << ":" << st.minVdsV << "|"
        << st.useMinId << ":" << st.minIdA << "|" << st.useMaxRds << ":" << st.maxRdsMohm;
    std::string k = key.str();
    if (k == st.lastQueryKey) return;
    st.lastQueryKey = k;

    DbSearchFilter f;
    f.query = st.searchBuf;
    f.scope = st.scope;
    f.category = (cat == "All") ? "ALL" : cat;
    f.mnaClass = st.selectedSubfamily;
    f.packageContains = st.pkgFilterBuf;
    f.hasSpiceOnly = st.hasSpiceOnly;
    f.verifiedOnly = st.verifiedOnlyFilter;
    if (st.useMinVds) f.minVoltageV = st.minVdsV;
    if (st.useMinId) f.minCurrentA = st.minIdA;
    if (st.useMaxRds) f.maxRdsOnOhm = st.maxRdsMohm * 1e-3;
    f.limit = 160;

    st.results = ComponentDatabase::instance().searchPartsAdvanced(f);
}

void renderSuitabilityBadges(const DbSimulationSuitability &suit) {
    auto chip = [](const char *lbl, bool ok) {
        drawBadge(lbl, ok ? ImVec4(0.11f, 0.50f, 0.24f, 1.0f) : ImVec4(0.28f, 0.30f, 0.34f, 1.0f));
        ImGui::SameLine();
    };
    chip("Electrical", suit.hasElectricalSpecs);
    chip("Thermal", suit.hasThermalMetrics);
    chip("Foster RC", suit.hasThermalRcNetwork);
    chip("Transient Zth", suit.hasThermalTransient);
    ImGui::NewLine();
    chip("Derating", suit.hasDerating);
    chip("Pin Limits", suit.hasPinLimits);
    chip("SOA Numeric", suit.hasSoaNumeric);
    chip("SPICE", suit.hasSpiceModel);
    ImGui::NewLine();
}

void renderConfigurableEditor(ComponentExplorerState &st, CircuitSimulator *sim, ExplorerAddResult &outAdd) {
    const auto &p = st.selectedPart;
    drawBadge("Configurable Model", ImVec4(0.10f, 0.42f, 0.72f, 1.0f));
    ImGui::SameLine();
    ImGui::TextDisabled("Generic simulation primitive (no MPN/package)");
    ImGui::Separator();

    ImGui::Text("%s", p.displayName.empty() ? p.name.c_str() : p.displayName.c_str());
    if (!p.description.empty()) {
        ImGui::TextWrapped("%s", p.description.c_str());
    }
    ImGui::Spacing();

    auto &ed = st.genericEdit;
    std::string cls = toLowerEx(p.mnaClass);

    if (cls == "resistor" || p.name == "Resistor") {
        ImGui::InputText("Resistance (e.g. 10k, 4.7k)", st.genericValueStr, sizeof(st.genericValueStr));
        double parsedR = ed.resistanceOhm;
        if (parseEngineeringValue(st.genericValueStr, parsedR) && parsedR > 0.0) {
            ed.resistanceOhm = parsedR;
        }
        ImGui::InputDouble("Rated power (W)", &ed.powerW, 0.05, 0.25, "%.3f");
        ImGui::InputDouble("Tolerance (%)", &ed.tolerancePct, 0.1, 1.0, "%.2f");
        ImGui::InputDouble("Max working voltage (V)", &ed.maxVoltageV, 5.0, 25.0, "%.1f");
        ImGui::InputDouble("TCR (ppm/C)", &ed.tcrPpmPerC, 10.0, 50.0, "%.0f");
        if (ImGui::CollapsingHeader("Thermal Network (optional)")) {
            ImGui::InputDouble("RthJA (C/W, 0=unspecified)", &ed.rthJaCPerW, 5.0, 25.0, "%.1f");
            ImGui::InputDouble("Thermal capacitance (J/C)", &ed.thermalCapJPerC, 0.05, 0.2, "%.3f");
            ImGui::TextDisabled("Rated power alone is insufficient for junction/body temperature.");
        }
        ImGui::Spacing();
        ImGui::TextDisabled("Model: Linear resistive | P = I^2 * R = V^2 / R");
        if (ImGui::Button("Add Resistor Instance", ImVec2(-1, 32))) {
            outAdd = addPartToSimulator(st, sim, p, ed.resistanceOhm);
        }
    } else if (cls == "capacitor" || p.name == "Capacitor") {
        ImGui::InputText("Capacitance (e.g. 10u, 100n)", st.genericValueStr, sizeof(st.genericValueStr));
        double parsedC = ed.capacitanceF;
        if (parseEngineeringValue(st.genericValueStr, parsedC) && parsedC > 0.0) {
            ed.capacitanceF = parsedC;
        }
        ImGui::InputDouble("Voltage rating (V)", &ed.capVoltageV, 1.0, 10.0, "%.1f");
        ImGui::InputDouble("ESR (Ohm)", &ed.esrOhm, 0.01, 0.1, "%.4f");
        ImGui::InputDouble("ESL (nH)", &ed.eslH, 0.1, 1.0, "%.2e");
        ImGui::InputDouble("Leakage current (A)", &ed.leakageA, 1e-8, 1e-7, "%.2e");
        ImGui::InputDouble("Tolerance (%)", &ed.tolerancePct, 1.0, 5.0, "%.1f");
        if (ImGui::Button("Add Capacitor Instance", ImVec2(-1, 32))) {
            outAdd = addPartToSimulator(st, sim, p, ed.capacitanceF);
        }
    } else if (cls == "inductor" || p.name == "Inductor") {
        ImGui::InputText("Inductance (e.g. 100u, 1m)", st.genericValueStr, sizeof(st.genericValueStr));
        double parsedL = ed.inductanceH;
        if (parseEngineeringValue(st.genericValueStr, parsedL) && parsedL > 0.0) {
            ed.inductanceH = parsedL;
        }
        ImGui::InputDouble("DCR (Ohm)", &ed.dcrOhm, 0.01, 0.1, "%.3f");
        ImGui::InputDouble("Saturation current Isat (A)", &ed.iSatA, 0.1, 1.0, "%.2f");
        ImGui::InputDouble("RMS thermal current Irms (A)", &ed.iRmsA, 0.1, 1.0, "%.2f");
        if (ImGui::Button("Add Inductor Instance", ImVec2(-1, 32))) {
            outAdd = addPartToSimulator(st, sim, p, ed.inductanceH);
        }
    } else if (cls == "opamp" || p.name == "OpAmp") {
        const char *absModes[] = {"Ideal", "Parametric", "SPICE"};
        ImGui::Combo("Abstraction level", &ed.opampAbstraction, absModes, 3);
        if (ed.opampAbstraction == 0) {
            ImGui::TextDisabled("Ideal: infinite open-loop gain, infinite Rin, zero Rout.");
        } else if (ed.opampAbstraction == 1) {
            ImGui::InputDouble("Open-loop gain (dB)", &ed.openLoopGainDb, 5.0, 10.0, "%.1f");
            ImGui::InputDouble("GBW (Hz)", &ed.gbwHz, 1e5, 1e6, "%.2e");
            ImGui::InputDouble("Slew rate (V/us)", &ed.slewRateVPerUs, 0.1, 1.0, "%.2f");
            ImGui::InputDouble("Input offset (mV)", &ed.inputOffsetMv, 0.1, 1.0, "%.2f");
            ImGui::InputDouble("Output swing headroom (V)", &ed.outputSwingV, 0.1, 0.5, "%.2f");
        } else {
            ImGui::TextDisabled("Attach a manufacturer or user-imported SPICE macro-model.");
        }
        if (ImGui::Button("Add Op-amp Instance", ImVec2(-1, 32))) {
            outAdd = addPartToSimulator(st, sim, p);
        }
    } else if (cls == "mosfet_n" || cls == "mosfet_p") {
        ImGui::InputDouble("VDS max (V)", &ed.vdsMaxV, 5.0, 20.0, "%.1f");
        ImGui::InputDouble("ID max (A)", &ed.idMaxA, 1.0, 5.0, "%.1f");
        ImGui::InputDouble("RDS(on) (Ohm)", &ed.rdsOnOhm, 0.005, 0.02, "%.4f");
        ImGui::InputDouble("VGS(th) (V)", &ed.vgsThV, 0.1, 0.5, "%.2f");
        ImGui::InputDouble("Gate charge Qg (C)", &ed.qgC, 1e-9, 1e-8, "%.2e");
        if (ImGui::Button("Add MOSFET Instance", ImVec2(-1, 32))) {
            outAdd = addPartToSimulator(st, sim, p);
        }
    } else if (cls == "diode" || cls == "zener" || cls == "led") {
        ImGui::InputDouble("Forward drop Vf (V)", &ed.vfV, 0.05, 0.2, "%.2f");
        ImGui::InputDouble("Breakdown voltage (V)", &ed.vBreakdownV, 1.0, 10.0, "%.1f");
        ImGui::InputDouble("Reverse leakage (A)", &ed.iRevLeakA, 1e-9, 1e-8, "%.2e");
        ImGui::InputDouble("Junction cap Cj (F)", &ed.cJunctionF, 1e-12, 1e-11, "%.2e");
        if (ImGui::Button("Add Diode Instance", ImVec2(-1, 32))) {
            outAdd = addPartToSimulator(st, sim, p);
        }
    } else if (cls == "bjt_npn" || cls == "bjt_pnp") {
        ImGui::InputDouble("Current gain (beta)", &ed.beta, 10.0, 50.0, "%.0f");
        ImGui::InputDouble("VBE (V)", &ed.vbeV, 0.05, 0.1, "%.2f");
        ImGui::InputDouble("Early voltage VA (V)", &ed.vEarlyV, 10.0, 25.0, "%.0f");
        if (ImGui::Button("Add BJT Instance", ImVec2(-1, 32))) {
            outAdd = addPartToSimulator(st, sim, p);
        }
    } else {
        if (p.hasEditableValue) {
            std::string lbl = p.valueLabel.empty() ? "Value" : p.valueLabel;
            if (!p.valueUnit.empty()) lbl += " (" + p.valueUnit + ")";
            ImGui::InputText(lbl.c_str(), st.genericValueStr, sizeof(st.genericValueStr));
        }
        double overrideVal = p.defaultValue;
        parseEngineeringValue(st.genericValueStr, overrideVal);
        if (ImGui::Button("Add Configurable Model", ImVec2(-1, 32))) {
            outAdd = addPartToSimulator(st, sim, p, p.hasEditableValue ? std::optional<double>(overrideVal) : std::nullopt);
        }
    }
    ImGui::Spacing();
    ImGui::TextDisabled("Each placement creates an independent instance with its own parameters.");
}

void renderPhysicalInspector(ComponentExplorerState &st, CircuitSimulator *sim, ExplorerAddResult &outAdd) {
    const auto &p = st.selectedPart;
    bool hasVariants = !st.selectedVariants.empty();

    // Header badges
    if (hasVariants) {
        drawBadge("Datasheet Verified", ImVec4(0.10f, 0.55f, 0.25f, 1.0f));
    } else {
        drawBadge("Unverified Catalog Record", ImVec4(0.60f, 0.40f, 0.08f, 1.0f));
    }
    ImGui::SameLine();
    if (st.selectedSpice.found) {
        drawBadge("SPICE", ImVec4(0.22f, 0.38f, 0.72f, 1.0f));
        ImGui::SameLine();
    }
    if (ImGui::SmallButton(isFavorite(st, p.partKey) ? "Unfav" : "Fav")) {
        toggleFavorite(st, p.partKey);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(isInCompare(st, p.partKey) ? "In Compare" : "Compare")) {
        toggleCompare(st, p);
    }

    ImGui::Text("%s", p.name.c_str());
    const DbVariant *activeVar = nullptr;
    for (const auto &v : st.selectedVariants) {
        if (v.variantId == st.selectedVariantId) { activeVar = &v; break; }
    }
    if (activeVar) {
        ImGui::TextDisabled("%s | %s", activeVar->manufacturer.c_str(), activeVar->package.c_str());
    } else if (!p.library.empty()) {
        ImGui::TextDisabled("Library: %s | Class: %s | Pins: %d",
                            p.library.c_str(), p.mnaClass.c_str(), p.pinCount);
    }

    // Package selector (never silently copies thermal data across packages)
    if (hasVariants) {
        std::string preview = activeVar ? (activeVar->package + " (" + activeVar->variantId + ")") : "Select package...";
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##PkgVariantSelector", preview.c_str())) {
            for (const auto &v : st.selectedVariants) {
                std::string lbl = v.package + " — " + v.variantId;
                bool sel = (v.variantId == st.selectedVariantId);
                if (ImGui::Selectable(lbl.c_str(), sel)) {
                    loadVariantDetails(st, v.variantId);
                }
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }

    if (ImGui::Button("Add Component to Schematic", ImVec2(-1, 30))) {
        outAdd = addPartToSimulator(st, sim, p, std::nullopt, st.selectedVariantId);
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Simulation suitability:");
    renderSuitabilityBadges(st.selectedSuitability);
    ImGui::Separator();

    if (ImGui::BeginTabBar("PhysicalDetailTabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        // 1. Electrical
        if (ImGui::BeginTabItem("Electrical")) {
            if (st.selectedSpecs.empty()) {
                ImGui::TextWrapped("No datasheet-verified electrical specifications loaded for this record.");
                ImGui::TextDisabled("Catalog presence does not imply verified ratings.");
            } else {
                // Quick KPI row from key specs
                std::string kpiV = "-", kpiI = "-", kpiR = "-", kpiT = "-";
                for (const auto &sp : st.selectedSpecs) {
                    const std::string &c = sp.parameterCode;
                    if (kpiV == "-" && (c == "VDS" || c == "VDSS" || c == "VRRM" || c == "VCES" || c == "VR"))
                        kpiV = formatSpecValue(sp);
                    if (kpiI == "-" && (c == "ID" || c == "ID_CONT" || c == "IC" || c == "IF_CONT" || c == "IF_AV"))
                        kpiI = formatSpecValue(sp);
                    if (kpiR == "-" && (c == "RDS_ON" || c == "RDSON"))
                        kpiR = formatSpecValue(sp);
                    if (kpiT == "-" && (c == "TJ_MAX" || c == "TJ"))
                        kpiT = formatSpecValue(sp);
                }
                if (ImGui::BeginTable("KpiGrid", 2, ImGuiTableFlags_SizingStretchSame)) {
                    ImGui::TableNextColumn(); drawKpiCard("Voltage Max", kpiV);
                    ImGui::TableNextColumn(); drawKpiCard("Current Max", kpiI);
                    ImGui::TableNextColumn(); drawKpiCard("RDS(on)", kpiR);
                    ImGui::TableNextColumn(); drawKpiCard("TJ Max", kpiT);
                    ImGui::EndTable();
                }

                if (ImGui::BeginTable("SpecTbl", 4,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                        ImVec2(0, 220))) {
                    ImGui::TableSetupColumn("Parameter", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 95);
                    ImGui::TableSetupColumn("Class", ImGuiTableColumnFlags_WidthFixed, 105);
                    ImGui::TableSetupColumn("Page", ImGuiTableColumnFlags_WidthFixed, 42);
                    ImGui::TableHeadersRow();
                    for (int i = 0; i < static_cast<int>(st.selectedSpecs.size()); ++i) {
                        const auto &sp = st.selectedSpecs[static_cast<size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        bool sel = (st.selectedSpecIndex == i);
                        std::string lbl = sp.parameterCode + "##sp" + std::to_string(i);
                        if (ImGui::Selectable(lbl.c_str(), sel, ImGuiSelectableFlags_SpanAllColumns)) {
                            st.selectedSpecIndex = i;
                        }
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(formatSpecValue(sp).c_str());
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(sp.ratingClass.c_str());
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(sp.sourcePage.c_str());
                    }
                    ImGui::EndTable();
                }

                // Provenance panel for clicked specification
                if (st.selectedSpecIndex >= 0 &&
                    st.selectedSpecIndex < static_cast<int>(st.selectedSpecs.size())) {
                    const auto &sp = st.selectedSpecs[static_cast<size_t>(st.selectedSpecIndex)];
                    ImGui::Spacing();
                    ImGui::BeginChild("ProvenanceBox", ImVec2(0, 88), true);
                    ImGui::TextColored(ImVec4(0.35f, 0.72f, 1.0f, 1.0f), "Provenance: %s", sp.parameterName.c_str());
                    ImGui::Text("Source: %s | Page: %s | Section: %s",
                                sp.sourceId.c_str(),
                                sp.sourcePage.empty() ? "-" : sp.sourcePage.c_str(),
                                sp.sourceSection.empty() ? "-" : sp.sourceSection.c_str());
                    if (!sp.testConditions.empty()) {
                        ImGui::TextWrapped("Conditions: %s", sp.testConditions.c_str());
                    }
                    if (!sp.notes.empty()) {
                        ImGui::TextDisabled("Note: %s", sp.notes.c_str());
                    }
                    ImGui::EndChild();
                }
            }
            ImGui::EndTabItem();
        }

        // 2. Thermal
        if (ImGui::BeginTabItem("Thermal")) {
            bool anyTherm = false;
            if (ImGui::BeginTable("ThermMetricsTbl", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("Metric");
                ImGui::TableSetupColumn("Value");
                ImGui::TableSetupColumn("Conditions");
                ImGui::TableHeadersRow();
                for (const auto &sp : st.selectedSpecs) {
                    if (sp.parameterCode.find("RTH") != std::string::npos ||
                        sp.parameterCode.find("R_TH") != std::string::npos ||
                        sp.parameterCode.find("PSI") != std::string::npos ||
                        sp.parameterCode == "TJ_MAX" || sp.parameterCode == "TJ" ||
                        sp.parameterCode == "PD_MAX" || sp.parameterCode == "PD") {
                        anyTherm = true;
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(sp.parameterCode.c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(formatSpecValue(sp).c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(sp.testConditions.c_str());
                    }
                }
                ImGui::EndTable();
            }
            if (!anyTherm) {
                ImGui::TextDisabled("No package-specific thermal metrics recorded for this part.");
            } else {
                ImGui::TextDisabled("Package metrics are characterization values and never copied between packages.");
            }

            if (!st.selectedThermalNet.empty()) {
                ImGui::Spacing();
                ImGui::Text("Foster/Cauer Thermal Network (%d branches)", static_cast<int>(st.selectedThermalNet.size()));
                if (ImGui::BeginTable("FosterTbl", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                    ImGui::TableSetupColumn("#");
                    ImGui::TableSetupColumn("R (C/W)");
                    ImGui::TableSetupColumn("C (J/C)");
                    ImGui::TableSetupColumn("tau (s)");
                    ImGui::TableHeadersRow();
                    for (const auto &el : st.selectedThermalNet) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn(); ImGui::Text("%d", el.networkOrder);
                        ImGui::TableNextColumn(); ImGui::Text("%.5g", el.resistanceCPerW);
                        ImGui::TableNextColumn(); ImGui::Text("%.5g", el.capacitanceJPerC);
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(formatOptVal(el.timeConstantS, "%.4e").c_str());
                    }
                    ImGui::EndTable();
                }
            }

            if (!st.selectedThermalTransient.empty()) {
                ImGui::Spacing();
                std::vector<float> zvals;
                zvals.reserve(st.selectedThermalTransient.size());
                for (const auto &pt : st.selectedThermalTransient) zvals.push_back(static_cast<float>(pt.zthCPerW));
                ImGui::Text("Transient Zth(t) (%d points)", static_cast<int>(zvals.size()));
                ImGui::PlotLines("##ZthPlot", zvals.data(), static_cast<int>(zvals.size()), 0, nullptr,
                                 FLT_MAX, FLT_MAX, ImVec2(-1, 80));
            }

            if (!st.selectedDerating.empty()) {
                ImGui::Spacing();
                std::vector<float> yvals;
                yvals.reserve(st.selectedDerating.size());
                for (const auto &pt : st.selectedDerating) yvals.push_back(static_cast<float>(pt.yValue));
                ImGui::Text("Derating Curve (%s vs %s)",
                            st.selectedDerating.front().yParameter.c_str(),
                            st.selectedDerating.front().xParameter.c_str());
                ImGui::PlotLines("##DeratPlot", yvals.data(), static_cast<int>(yvals.size()), 0, nullptr,
                                 0.0f, FLT_MAX, ImVec2(-1, 70));
            }
            ImGui::EndTabItem();
        }

        // 3. Pinout & Pin Limits
        if (ImGui::BeginTabItem("Pinout")) {
            if (!st.selectedPins.empty()) {
                ImGui::Text("Package Pins (%d)", static_cast<int>(st.selectedPins.size()));
                if (ImGui::BeginTable("PinsTbl", 4,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                        ImVec2(0, 150))) {
                    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 34);
                    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 76);
                    ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 70);
                    ImGui::TableSetupColumn("Function");
                    ImGui::TableHeadersRow();
                    for (const auto &pin : st.selectedPins) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pin.pinNumber.c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pin.pinName.c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pin.electricalType.c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pin.function.c_str());
                    }
                    ImGui::EndTable();
                }
            } else if (!st.selectedKicadPins.empty()) {
                ImGui::TextDisabled("Unverified KiCad symbol pins (%d)", static_cast<int>(st.selectedKicadPins.size()));
                if (ImGui::BeginTable("KicadPinsTbl", 3,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                        ImVec2(0, 150))) {
                    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 40);
                    ImGui::TableSetupColumn("Name");
                    ImGui::TableSetupColumn("Type");
                    ImGui::TableHeadersRow();
                    for (const auto &pin : st.selectedKicadPins) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pin.pinNumber.c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pin.pinName.c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pin.electricalType.c_str());
                    }
                    ImGui::EndTable();
                }
            } else {
                ImGui::TextDisabled("No pin mapping recorded.");
            }

            if (!st.selectedPinLimits.empty()) {
                ImGui::Spacing();
                ImGui::Text("Pin-Level Limits (%d)", static_cast<int>(st.selectedPinLimits.size()));
                if (ImGui::BeginTable("PinLimTbl", 4,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                        ImVec2(0, 160))) {
                    ImGui::TableSetupColumn("Pin/Path");
                    ImGui::TableSetupColumn("Param");
                    ImGui::TableSetupColumn("Limit");
                    ImGui::TableSetupColumn("Class");
                    ImGui::TableHeadersRow();
                    for (const auto &pl : st.selectedPinLimits) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(pl.pinNumber.empty() ? pl.pinName.c_str()
                                                                    : (pl.pinNumber + " " + pl.pinName).c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pl.parameterCode.c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(formatPinLimitValue(pl).c_str());
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(pl.ratingClass.c_str());
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::EndTabItem();
        }

        // 4. SOA
        if (ImGui::BeginTabItem("SOA")) {
            if (st.selectedSoa.empty()) {
                ImGui::TextWrapped("No numeric Safe Operating Area (SOA) coordinates are stored for this variant.");
                ImGui::TextDisabled("Graphical-only datasheet SOA plots are not synthesized into fabricated coordinates.");
            } else {
                ImGui::Text("SOA Data Points (%d)", static_cast<int>(st.selectedSoa.size()));
            }
            ImGui::EndTabItem();
        }

        // 5. Models (SPICE)
        if (ImGui::BeginTabItem("Models")) {
            if (st.selectedSpice.found) {
                ImGui::Text("SPICE Type: %s | Model: %s",
                            st.selectedSpice.spiceType.c_str(),
                            st.selectedSpice.spiceModelName.c_str());
                ImGui::TextDisabled("MNA class: %s | Pins: %d",
                                    st.selectedSpice.mnaClass.c_str(),
                                    st.selectedSpice.pinCount);
                ImGui::InputTextMultiline("##SpiceNetlistView",
                    const_cast<char *>(st.selectedSpice.ngspiceNetlist.c_str()),
                    st.selectedSpice.ngspiceNetlist.size() + 1,
                    ImVec2(-1, 200), ImGuiInputTextFlags_ReadOnly);
            } else {
                ImGui::TextDisabled("No normalized SPICE model attached to this part.");
            }
            ImGui::EndTabItem();
        }

        // 6. Sources
        if (ImGui::BeginTabItem("Sources")) {
            if (!st.selectedSource.sourceId.empty()) {
                ImGui::TextWrapped("%s", st.selectedSource.documentTitle.c_str());
                ImGui::Text("Manufacturer: %s", st.selectedSource.manufacturer.c_str());
                ImGui::Text("Doc #: %s | Rev: %s",
                            st.selectedSource.documentNumber.c_str(),
                            st.selectedSource.revision.c_str());
                ImGui::Text("Published: %s | Verified: %s",
                            st.selectedSource.publicationDate.c_str(),
                            st.selectedSource.verifiedAccessDate.c_str());
                ImGui::TextWrapped("URL: %s", st.selectedSource.canonicalUrl.c_str());
                if (!st.selectedSource.sourceNotes.empty()) {
                    ImGui::Spacing();
                    ImGui::TextDisabled("%s", st.selectedSource.sourceNotes.c_str());
                }
            } else {
                ImGui::TextDisabled("No verified manufacturer source document linked.");
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void renderModelBuilderTab(ComponentExplorerState &st, CircuitSimulator *sim, ExplorerAddResult &outAdd) {
    const char *families[] = {"Resistor", "Capacitor", "Inductor", "Diode", "BJT",
                              "MOSFET", "Op-amp", "Comparator", "Voltage Source", "Current Source"};
    ImGui::Columns(2, "ModelBuilderCols", true);
    ImGui::SetColumnWidth(0, 320.0f);

    ImGui::Text("Custom Model Templates");
    ImGui::Separator();
    if (st.customModels.empty()) {
        ImGui::TextDisabled("No custom templates saved yet.");
    }
    for (size_t i = 0; i < st.customModels.size(); ++i) {
        const auto &m = st.customModels[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginChild("TplCard", ImVec2(0, 62), true);
        ImGui::Text("%s", m.name.c_str());
        ImGui::TextDisabled("%s | %s", m.family.c_str(), m.description.c_str());
        if (ImGui::SmallButton("Add to Schematic")) {
            DbPartSummary p;
            p.partKey = "CORE:" + m.family;
            p.name = m.family;
            p.displayName = m.name;
            p.mnaClass = m.mnaClass;
            p.isCore = true;
            p.defaultValue = m.params.resistanceOhm;
            if (m.family == "Capacitor") p.defaultValue = m.params.capacitanceF;
            else if (m.family == "Inductor") p.defaultValue = m.params.inductanceH;
            outAdd = addPartToSimulator(st, sim, p, p.defaultValue);
        }
        ImGui::EndChild();
        ImGui::PopID();
    }

    ImGui::NextColumn();
    ImGui::Text("Create Configurable Model Template");
    ImGui::Separator();
    ImGui::Combo("Component family", &st.builderFamilyIdx, families, IM_ARRAYSIZE(families));
    ImGui::InputText("Template name", st.builderNameBuf, sizeof(st.builderNameBuf));
    ImGui::InputText("Description", st.builderDescBuf, sizeof(st.builderDescBuf));
    ImGui::Spacing();

    auto &bp = st.builderParams;
    switch (st.builderFamilyIdx) {
        case 0: // Resistor
            ImGui::InputDouble("Resistance (Ohm)", &bp.resistanceOhm, 100.0, 1000.0, "%.2f");
            ImGui::InputDouble("Rated power (W)", &bp.powerW, 0.05, 0.25, "%.3f");
            ImGui::InputDouble("Tolerance (%)", &bp.tolerancePct, 0.1, 1.0, "%.2f");
            ImGui::InputDouble("Max voltage (V)", &bp.maxVoltageV, 5.0, 25.0, "%.1f");
            ImGui::InputDouble("TCR (ppm/C)", &bp.tcrPpmPerC, 10.0, 50.0, "%.0f");
            break;
        case 1: // Capacitor
            ImGui::InputDouble("Capacitance (F)", &bp.capacitanceF, 1e-6, 1e-5, "%.3e");
            ImGui::InputDouble("Voltage rating (V)", &bp.capVoltageV, 1.0, 10.0, "%.1f");
            ImGui::InputDouble("ESR (Ohm)", &bp.esrOhm, 0.01, 0.1, "%.4f");
            ImGui::InputDouble("ESL (H)", &bp.eslH, 1e-10, 1e-9, "%.2e");
            break;
        case 2: // Inductor
            ImGui::InputDouble("Inductance (H)", &bp.inductanceH, 1e-5, 1e-4, "%.3e");
            ImGui::InputDouble("DCR (Ohm)", &bp.dcrOhm, 0.01, 0.1, "%.3f");
            ImGui::InputDouble("Isat (A)", &bp.iSatA, 0.1, 1.0, "%.2f");
            ImGui::InputDouble("Irms (A)", &bp.iRmsA, 0.1, 1.0, "%.2f");
            break;
        case 5: // MOSFET
            ImGui::InputDouble("VDS max (V)", &bp.vdsMaxV, 5.0, 20.0, "%.1f");
            ImGui::InputDouble("ID max (A)", &bp.idMaxA, 1.0, 5.0, "%.1f");
            ImGui::InputDouble("RDS(on) (Ohm)", &bp.rdsOnOhm, 0.005, 0.02, "%.4f");
            ImGui::InputDouble("VGS(th) (V)", &bp.vgsThV, 0.1, 0.5, "%.2f");
            break;
        case 6: // Op-amp
            {
                const char *modes[] = {"Ideal", "Parametric", "SPICE"};
                ImGui::Combo("Abstraction", &bp.opampAbstraction, modes, 3);
                ImGui::InputDouble("Gain (dB)", &bp.openLoopGainDb, 5.0, 10.0, "%.1f");
                ImGui::InputDouble("GBW (Hz)", &bp.gbwHz, 1e5, 1e6, "%.2e");
                ImGui::InputDouble("Slew rate (V/us)", &bp.slewRateVPerUs, 0.1, 1.0, "%.2f");
            }
            break;
        default:
            ImGui::InputDouble("Primary value", &bp.sourceValue, 0.5, 5.0, "%.3f");
            ImGui::InputDouble("Internal resistance (Ohm)", &bp.sourceInternalOhm, 0.01, 1.0, "%.3f");
            break;
    }

    ImGui::Spacing();
    if (ImGui::Button("Save Template", ImVec2(160, 30))) {
        CustomModelTemplate tpl;
        tpl.id = "CUSTOM:" + std::to_string(st.customModels.size() + 1);
        tpl.name = st.builderNameBuf;
        tpl.family = families[st.builderFamilyIdx];
        tpl.mnaClass = toLowerEx(tpl.family);
        tpl.description = st.builderDescBuf;
        tpl.params = bp;
        st.customModels.push_back(std::move(tpl));
        st.statusMsg = "Saved custom model template.";
    }
    ImGui::Columns(1);
}

void renderVerificationTab(ComponentExplorerState &st) {
    if (ImGui::BeginTabBar("VerificationSubTabs")) {
        if (ImGui::BeginTabItem("Datasheet Sources (15)")) {
            if (ImGui::BeginTable("SourcesTbl", 5,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                    ImVec2(0, -1))) {
                ImGui::TableSetupColumn("Manufacturer", ImGuiTableColumnFlags_WidthFixed, 160);
                ImGui::TableSetupColumn("Document Title", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Doc #", ImGuiTableColumnFlags_WidthFixed, 95);
                ImGui::TableSetupColumn("Rev", ImGuiTableColumnFlags_WidthFixed, 55);
                ImGui::TableSetupColumn("Verified", ImGuiTableColumnFlags_WidthFixed, 90);
                ImGui::TableHeadersRow();
                for (const auto &src : st.allSources) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(src.manufacturer.c_str());
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(src.documentTitle.c_str());
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(src.documentNumber.c_str());
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(src.revision.c_str());
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(src.verifiedAccessDate.c_str());
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Verified Variants (27)")) {
            if (ImGui::BeginTable("VerVarTbl", 5,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                    ImVec2(0, -1))) {
                ImGui::TableSetupColumn("Part", ImGuiTableColumnFlags_WidthFixed, 120);
                ImGui::TableSetupColumn("Manufacturer", ImGuiTableColumnFlags_WidthFixed, 165);
                ImGui::TableSetupColumn("Package", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Pins", ImGuiTableColumnFlags_WidthFixed, 45);
                ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 120);
                ImGui::TableHeadersRow();
                for (const auto &v : st.allVerifiedVariants) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    if (ImGui::Selectable(v.canonicalPartNumber.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) {
                        DbPartSummary p;
                        p.partKey = "VAR:" + v.variantId;
                        p.sourceTable = "component_variants";
                        p.library = v.manufacturer;
                        p.name = v.canonicalPartNumber;
                        p.displayName = v.canonicalPartNumber + " (" + v.package + ")";
                        p.isVerified = true;
                        p.manufacturer = v.manufacturer;
                        p.package = v.package;
                        p.pinCount = v.pinCount;
                        selectPart(st, p);
                        st.destinationTab = 0;
                    }
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(v.manufacturer.c_str());
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(v.package.c_str());
                    ImGui::TableNextColumn(); ImGui::Text("%d", v.pinCount);
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(v.verificationStatus.c_str());
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Add / Verify Component")) {
            const char *steps[] = {"1. Identify", "2. Package", "3. Documentation",
                                   "4. Specifications", "5. Verify", "6. Save"};
            for (int i = 0; i < 6; ++i) {
                if (i > 0) ImGui::SameLine();
                bool active = (st.activeDraft.step == i);
                if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.45f, 0.78f, 1.0f));
                if (ImGui::SmallButton(steps[i])) st.activeDraft.step = i;
                if (active) ImGui::PopStyleColor();
            }
            ImGui::Separator();
            auto &d = st.activeDraft;
            if (d.step == 0) {
                ImGui::InputText("Manufacturer", d.manufacturer, sizeof(d.manufacturer));
                ImGui::InputText("Exact MPN", d.mpn, sizeof(d.mpn));
            } else if (d.step == 1) {
                ImGui::InputText("Package (e.g. TO-220, SOIC-8)", d.package, sizeof(d.package));
                ImGui::InputText("Ordering suffix", d.orderableSuffix, sizeof(d.orderableSuffix));
            } else if (d.step == 2) {
                ImGui::InputText("Document title", d.docTitle, sizeof(d.docTitle));
                ImGui::InputText("Document number", d.docNumber, sizeof(d.docNumber));
                ImGui::InputText("Revision", d.docRevision, sizeof(d.docRevision));
                ImGui::InputText("Canonical URL", d.docUrl, sizeof(d.docUrl));
            } else if (d.step == 3) {
                ImGui::TextWrapped("Enter electrical limits, operating conditions, pin limits, thermal metrics, and derating curves with exact units and test conditions.");
                ImGui::InputTextMultiline("Specification notes", d.notes, sizeof(d.notes), ImVec2(-1, 140));
            } else if (d.step == 4) {
                ImGui::TextWrapped("Review provenance: every extracted value must carry a source document, page, unit, condition, and rating class. Missing values remain explicitly NULL/unknown.");
                ImGui::Text("MPN: %s | Mfg: %s | Pkg: %s | Doc: %s Rev %s",
                            d.mpn, d.manufacturer, d.package, d.docNumber, d.docRevision);
            } else {
                ImGui::TextWrapped("Drafts are stored separately from the read-only shipped SimReady SQLite database to preserve its verified SHA-256 integrity.");
                if (ImGui::Button("Save Verification Draft", ImVec2(200, 30))) {
                    st.drafts.push_back(d);
                    st.activeDraft = VerificationDraft{};
                    st.statusMsg = "Saved verification draft.";
                }
            }
            if (!st.drafts.empty()) {
                ImGui::Spacing();
                ImGui::Text("Saved Drafts (%d):", static_cast<int>(st.drafts.size()));
                for (const auto &dr : st.drafts) {
                    ImGui::BulletText("%s — %s (%s)", dr.manufacturer, dr.mpn, dr.package);
                }
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void renderCompareModal(ComponentExplorerState &st) {
    if (!st.showCompareWindow) return;
    ImGui::SetNextWindowSize(ImVec2(760, 380), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Component Comparison", &st.showCompareWindow)) {
        if (st.compareList.empty()) {
            ImGui::TextDisabled("Select up to 4 components using the Compare button.");
        } else {
            int cols = static_cast<int>(st.compareList.size()) + 1;
            if (ImGui::BeginTable("CompareTbl", cols,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable)) {
                ImGui::TableSetupColumn("Attribute");
                for (const auto &p : st.compareList) {
                    ImGui::TableSetupColumn(p.name.c_str());
                }
                ImGui::TableHeadersRow();

                auto row = [&](const char *attr, auto getter) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(attr);
                    for (const auto &p : st.compareList) {
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(getter(p).c_str());
                    }
                };
                row("Type", [](const DbPartSummary &p) -> std::string { return p.isCore ? "Configurable Model" : (p.isVerified ? "Datasheet Verified" : "Catalog Record"); });
                row("Category", [](const DbPartSummary &p) { return p.uiCategory; });
                row("Class", [](const DbPartSummary &p) { return p.mnaClass; });
                row("Library / Mfg", [](const DbPartSummary &p) { return p.manufacturer.empty() ? p.library : p.manufacturer; });
                row("Package", [](const DbPartSummary &p) { return p.package.empty() ? "-" : p.package; });
                row("Pins", [](const DbPartSummary &p) { return std::to_string(p.pinCount); });
                ImGui::EndTable();
            }
            if (ImGui::Button("Clear Comparison")) {
                st.compareList.clear();
            }
        }
    }
    ImGui::End();
}

} // namespace

void openComponentExplorer(ComponentExplorerState &state, bool focusSearch) {
    state.isOpen = true;
    state.focusSearchNext = focusSearch;
    ensureInitialized(state);
}

ExplorerAddResult renderComponentExplorer(ComponentExplorerState &state, CircuitSimulator *sim) {
    ExplorerAddResult outAdd;
    if (!state.isOpen) return outAdd;

    ensureInitialized(state);
    refreshResultsIfNeeded(state);

    ImGui::SetNextWindowSize(ImVec2(1160, 720), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Component Library Explorer", &state.isOpen, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return outAdd;
    }

    // Top bar: Destinations + DB summary + Compare shortcut
    {
        auto stats = ComponentDatabase::instance().stats();
        auto destBtn = [&](const char *lbl, int idx) {
            bool active = (state.destinationTab == idx);
            if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.45f, 0.78f, 1.0f));
            if (ImGui::Button(lbl)) state.destinationTab = idx;
            if (active) ImGui::PopStyleColor();
        };
        destBtn("Component Explorer", 0);
        ImGui::SameLine();
        destBtn("Model Builder", 1);
        ImGui::SameLine();
        destBtn("Verification & Sources", 2);
        ImGui::SameLine();
        if (!state.compareList.empty()) {
            std::string cmpLbl = "Compare (" + std::to_string(state.compareList.size()) + ")";
            if (ImGui::Button(cmpLbl.c_str())) state.showCompareWindow = true;
            ImGui::SameLine();
        }
        ImGui::TextDisabled("  %d catalog | %d verified variants | %d datasheets | %d SPICE",
                            stats.catalogCount, stats.variantCount, stats.datasheetSourceCount, stats.spiceModels);
    }
    ImGui::Separator();

    if (state.destinationTab == 1) {
        renderModelBuilderTab(state, sim, outAdd);
        ImGui::End();
        renderCompareModal(state);
        return outAdd;
    }
    if (state.destinationTab == 2) {
        renderVerificationTab(state);
        ImGui::End();
        renderCompareModal(state);
        return outAdd;
    }

    // Global Search Bar (Ctrl+K focusable)
    if (state.focusSearchNext) {
        ImGui::SetKeyboardFocusHere();
        state.focusSearchNext = false;
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 130.0f);
    ImGui::InputTextWithHint("##ExplorerSearch",
        "Search component, MPN, value, spec (e.g. 10k resistor, 60V 30A MOSFET, LM358, TO-220)...  [Ctrl+K]",
        state.searchBuf, sizeof(state.searchBuf));
    ImGui::SameLine();
    if (ImGui::Button("Clear", ImVec2(55, 0))) {
        state.searchBuf[0] = '\0';
        state.pkgFilterBuf[0] = '\0';
        state.selectedSubfamily.clear();
        state.hasSpiceOnly = false;
        state.verifiedOnlyFilter = false;
        state.useMinVds = false;
        state.useMinId = false;
        state.useMaxRds = false;
    }
    ImGui::SameLine();
    if (ImGui::Button(state.tableView ? "Cards" : "Table", ImVec2(60, 0))) {
        state.tableView = !state.tableView;
    }
    ImGui::Separator();

    ImVec2 avail = ImGui::GetContentRegionAvail();
    float bodyH = std::max(260.0f, avail.y - 22.0f);
    float leftW = std::clamp(avail.x * 0.21f, 200.0f, 255.0f);
    float rightW = std::clamp(avail.x * 0.36f, 340.0f, 470.0f);
    float midW = std::max(240.0f, avail.x - leftW - rightW - 16.0f);

    // ---- LEFT PANE: Navigation ----
    ImGui::BeginChild("ExplorerLeftPane", ImVec2(leftW, bodyH), true);
    {
        ImGui::TextDisabled("SCOPE");
        auto scopeBtn = [&](const char *lbl, SearchScope s) {
            bool act = (state.scope == s);
            if (act) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.45f, 0.78f, 1.0f));
            if (ImGui::Button(lbl, ImVec2(-1, 0))) state.scope = s;
            if (act) ImGui::PopStyleColor();
        };
        scopeBtn("All Components", SearchScope::All);
        scopeBtn("Configurable Models", SearchScope::GenericModels);
        scopeBtn("Manufacturer Parts", SearchScope::ManufacturerParts);
        scopeBtn("Datasheet Verified (27)", SearchScope::VerifiedOnly);

        ImGui::Spacing();
        ImGui::TextDisabled("QUICK ADD");
        auto quickAddBtn = [&](const char *lbl, const char *coreName) {
            if (ImGui::Button(lbl, ImVec2(32, 26))) {
                auto p = ComponentDatabase::instance().getCatalogPart(std::string("CORE:") + coreName);
                if (p.partKey.empty()) { p.partKey = std::string("CORE:") + coreName; p.name = coreName; p.isCore = true; }
                selectPart(state, p);
                outAdd = addPartToSimulator(state, sim, p);
            }
        };
        quickAddBtn("R", "Resistor"); ImGui::SameLine();
        quickAddBtn("C", "Capacitor"); ImGui::SameLine();
        quickAddBtn("L", "Inductor"); ImGui::SameLine();
        quickAddBtn("V", "Vcc5V"); ImGui::SameLine();
        quickAddBtn("A", "OpAmp"); ImGui::SameLine();
        quickAddBtn("M", "NmosFet");

        ImGui::Spacing();
        ImGui::TextDisabled("CATEGORIES");
        for (int i = 0; i < static_cast<int>(state.categories.size()); ++i) {
            bool sel = (state.selectedCategoryIdx == i);
            if (ImGui::Selectable(state.categories[static_cast<size_t>(i)].c_str(), sel)) {
                state.selectedCategoryIdx = i;
                state.selectedSubfamily.clear();
                std::string c = (i == 0) ? "ALL" : state.categories[static_cast<size_t>(i)];
                state.subfamilies = ComponentDatabase::instance().getSubfamiliesForCategory(c);
            }
        }

        ImGui::Spacing();
        ImGui::TextDisabled("FILTERS");
        ImGui::Checkbox("Has SPICE model", &state.hasSpiceOnly);
        ImGui::Checkbox("Verified datasheet only", &state.verifiedOnlyFilter);
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##PkgFilter", "Package (TO-220, SOIC-8...)",
                                 state.pkgFilterBuf, sizeof(state.pkgFilterBuf));

        if (state.scope == SearchScope::VerifiedOnly || state.verifiedOnlyFilter ||
            containsEx(state.searchBuf, "mosfet") || containsEx(state.selectedSubfamily, "mosfet")) {
            ImGui::Spacing();
            ImGui::TextDisabled("ELECTRICAL LIMITS");
            ImGui::Checkbox("VDS >= (V)", &state.useMinVds);
            if (state.useMinVds) { ImGui::SetNextItemWidth(-1); ImGui::InputFloat("##MinVds", &state.minVdsV, 5.0f, 20.0f, "%.0f"); }
            ImGui::Checkbox("ID >= (A)", &state.useMinId);
            if (state.useMinId) { ImGui::SetNextItemWidth(-1); ImGui::InputFloat("##MinId", &state.minIdA, 1.0f, 10.0f, "%.0f"); }
            ImGui::Checkbox("RDS(on) <= (mOhm)", &state.useMaxRds);
            if (state.useMaxRds) { ImGui::SetNextItemWidth(-1); ImGui::InputFloat("##MaxRds", &state.maxRdsMohm, 5.0f, 20.0f, "%.1f"); }
        }

        if (!state.recentlyUsed.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("RECENTLY USED");
            for (const auto &r : state.recentlyUsed) {
                std::string lbl = (r.displayName.empty() ? r.name : r.displayName) + "##rec" + r.partKey;
                if (ImGui::Selectable(lbl.c_str(), false)) {
                    selectPart(state, r);
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // ---- MIDDLE PANE: Discovery ----
    ImGui::BeginChild("ExplorerMidPane", ImVec2(midW, bodyH), true);
    {
        ImGui::Text("%d results", static_cast<int>(state.results.size()));
        if (!state.selectedSubfamily.empty()) {
            ImGui::SameLine();
            std::string clr = "x " + state.selectedSubfamily;
            if (ImGui::SmallButton(clr.c_str())) state.selectedSubfamily.clear();
        }
        ImGui::Separator();

        if (state.results.empty()) {
            ImGui::TextDisabled("No matching components. Try broadening your query or clearing filters.");
        } else if (state.tableView) {
            if (ImGui::BeginTable("ResultsTbl", 4,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                    ImVec2(0, -1))) {
                ImGui::TableSetupColumn("Component", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("System", ImGuiTableColumnFlags_WidthFixed, 92);
                ImGui::TableSetupColumn("Class", ImGuiTableColumnFlags_WidthFixed, 90);
                ImGui::TableSetupColumn("Pins", ImGuiTableColumnFlags_WidthFixed, 42);
                ImGui::TableHeadersRow();
                for (size_t i = 0; i < state.results.size(); ++i) {
                    const auto &p = state.results[i];
                    bool sel = state.hasSelection && state.selectedPart.partKey == p.partKey;
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    std::string lbl = (p.displayName.empty() ? p.name : p.displayName) + "##rtbl" + std::to_string(i);
                    if (ImGui::Selectable(lbl.c_str(), sel, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                        selectPart(state, p);
                        if (ImGui::IsMouseDoubleClicked(0)) {
                            outAdd = addPartToSimulator(state, sim, p);
                        }
                    }
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(p.isCore ? "Generic" : (p.isVerified ? "Verified" : "Catalog"));
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(p.mnaClass.c_str());
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", p.pinCount);
                }
                ImGui::EndTable();
            }
        } else {
            for (size_t i = 0; i < state.results.size(); ++i) {
                const auto &p = state.results[i];
                bool sel = state.hasSelection && state.selectedPart.partKey == p.partKey;
                ImGui::PushID(static_cast<int>(i));
                if (sel) ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.14f, 0.25f, 0.38f, 0.65f));
                ImGui::BeginChild("ResCard", ImVec2(0, 62), true, ImGuiWindowFlags_NoScrollbar);
                if (p.isCore) {
                    drawBadge("Generic", ImVec4(0.10f, 0.42f, 0.72f, 1.0f));
                } else if (p.isVerified) {
                    drawBadge("Verified", ImVec4(0.10f, 0.55f, 0.25f, 1.0f));
                } else {
                    drawBadge("Catalog", ImVec4(0.35f, 0.38f, 0.42f, 1.0f));
                }
                ImGui::SameLine();
                std::string title = p.displayName.empty() ? p.name : p.displayName;
                if (ImGui::Selectable(title.c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(midW - 140.0f, 0))) {
                    selectPart(state, p);
                    if (ImGui::IsMouseDoubleClicked(0)) {
                        outAdd = addPartToSimulator(state, sim, p);
                    }
                }
                ImGui::SameLine(ImGui::GetWindowWidth() - 56.0f);
                if (ImGui::SmallButton("Add")) {
                    selectPart(state, p);
                    outAdd = addPartToSimulator(state, sim, p);
                }
                if (p.isCore) {
                    ImGui::TextDisabled("%s | Configurable simulation model", p.uiCategory.c_str());
                } else {
                    ImGui::TextDisabled("%s | %s | %d pins",
                                        p.manufacturer.empty() ? p.library.c_str() : p.manufacturer.c_str(),
                                        p.mnaClass.c_str(), p.pinCount);
                }
                ImGui::EndChild();
                if (sel) ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // ---- RIGHT PANE: Inspector ----
    ImGui::BeginChild("ExplorerRightPane", ImVec2(rightW, bodyH), true);
    {
        if (!state.hasSelection) {
            ImGui::TextDisabled("Select a component to inspect its model parameters or datasheet profile.");
            ImGui::Spacing();
            ImGui::TextWrapped("Configurable Models are parameterized mathematical primitives. Manufacturer Parts are physical devices with package-specific ratings, thermal metrics, and pin limits.");
        } else if (state.selectedPart.isCore) {
            renderConfigurableEditor(state, sim, outAdd);
        } else {
            renderPhysicalInspector(state, sim, outAdd);
        }
    }
    ImGui::EndChild();

    // Footer status
    ImGui::TextDisabled("%s", state.statusMsg.empty()
                                  ? "Tip: Press Ctrl+K from Circuit Studio to open Component Library Explorer."
                                  : state.statusMsg.c_str());
    ImGui::End();
    renderCompareModal(state);
    return outAdd;
}

} // namespace bopcore

