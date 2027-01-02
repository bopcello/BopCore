#pragma once
#include "../circuit/circuit_sim.h"
#include "../core/component_db.h"
#include <string>
#include <vector>

namespace bopcore {

struct ConfigurableModelParams {
    // Resistor
    double resistanceOhm = 10000.0;
    double powerW = 0.25;
    double tolerancePct = 1.0;
    double maxVoltageV = 200.0;
    double tcrPpmPerC = 100.0;
    double rthJaCPerW = 0.0;       // 0 = unspecified/optional
    double thermalCapJPerC = 0.0;  // 0 = unspecified/optional

    // Capacitor
    double capacitanceF = 10e-6;
    double esrOhm = 0.05;
    double eslH = 1e-9;
    double leakageA = 1e-7;
    double capVoltageV = 25.0;

    // Inductor
    double inductanceH = 100e-6;
    double dcrOhm = 0.1;
    double iSatA = 2.0;
    double iRmsA = 1.5;

    // Diode
    double vfV = 0.7;
    double iRevLeakA = 1e-8;
    double vBreakdownV = 100.0;
    double cJunctionF = 4e-12;

    // BJT
    double beta = 150.0;
    double vbeV = 0.65;
    double vEarlyV = 100.0;

    // MOSFET
    double rdsOnOhm = 0.05;
    double vgsThV = 2.0;
    double qgC = 30e-9;
    double vdsMaxV = 60.0;
    double idMaxA = 20.0;

    // Op-amp
    int opampAbstraction = 1; // 0=Ideal, 1=Parametric, 2=SPICE
    double openLoopGainDb = 100.0;
    double gbwHz = 1e6;
    double slewRateVPerUs = 0.5;
    double inputOffsetMv = 2.0;
    double outputSwingV = 1.5;

    // Comparator
    double compThresholdV = 1.65;
    double compHysteresisMv = 10.0;
    double compPropDelayNs = 300.0;

    // Voltage / Current source
    double sourceValue = 5.0;
    double sourceInternalOhm = 0.01;
    int sourceWaveform = 0; // 0=DC, 1=Square, 2=Sine, 3=Triangle
};

struct CustomModelTemplate {
    std::string id;
    std::string name;
    std::string family;     // "Resistor", "Capacitor", etc.
    std::string mnaClass;   // "resistor", "capacitor", etc.
    std::string description;
    ConfigurableModelParams params;
};

struct VerificationDraft {
    int step = 0; // 0..5 guided workflow
    char manufacturer[128]{};
    char mpn[128]{};
    char package[128]{};
    char orderableSuffix[64]{};
    char docTitle[192]{};
    char docNumber[64]{};
    char docRevision[32]{};
    char docUrl[256]{};
    char notes[512]{};
};

struct ComponentExplorerState {
    bool isOpen = false;
    bool focusSearchNext = false;
    int destinationTab = 0; // 0=Explorer, 1=Model Builder, 2=Verification & Sources

    // Search & Filters
    char searchBuf[192]{};
    SearchScope scope = SearchScope::All;
    int selectedCategoryIdx = 0;
    std::string selectedSubfamily;
    char pkgFilterBuf[64]{};
    bool hasSpiceOnly = false;
    bool verifiedOnlyFilter = false;
    bool tableView = false;

    // MOSFET / Semiconductor faceted numeric filters
    bool useMinVds = false;
    float minVdsV = 60.0f;
    bool useMinId = false;
    float minIdA = 20.0f;
    bool useMaxRds = false;
    float maxRdsMohm = 50.0f;

    // Dirty tracking
    bool initialized = false;
    std::string lastQueryKey;
    std::vector<std::string> categories;
    std::vector<std::string> subfamilies;
    std::vector<DbPartSummary> results;
    std::vector<DbPartSummary> recentlyUsed;
    std::vector<std::string> favorites;
    std::vector<DbPartSummary> compareList;
    bool showCompareWindow = false;

    // Selection & Inspector state
    bool hasSelection = false;
    DbPartSummary selectedPart;
    std::string selectedVariantId;
    std::vector<DbVariant> selectedVariants;
    std::vector<DbSpecification> selectedSpecs;
    std::vector<DbPackagePin> selectedPins;
    std::vector<DbPinLimit> selectedPinLimits;
    std::vector<DbThermalNetworkElement> selectedThermalNet;
    std::vector<DbThermalTransientPoint> selectedThermalTransient;
    std::vector<DbDeratingPoint> selectedDerating;
    std::vector<DbSoaPoint> selectedSoa;
    DbDatasheetSource selectedSource;
    DbSpiceModel selectedSpice;
    DbSimulationSuitability selectedSuitability;
    std::vector<DbPinInfo> selectedKicadPins;
    int selectedSpecIndex = -1; // For provenance panel
    ConfigurableModelParams genericEdit;
    char genericValueStr[64] = "10k";

    // Model Builder state
    std::vector<CustomModelTemplate> customModels;
    int builderFamilyIdx = 0;
    char builderNameBuf[96] = "Custom 10k Resistor";
    char builderDescBuf[192] = "User-defined configurable simulation model";
    ConfigurableModelParams builderParams;

    // Verification & Sources state
    std::vector<DbDatasheetSource> allSources;
    std::vector<DbVariant> allVerifiedVariants;
    std::vector<VerificationDraft> drafts;
    VerificationDraft activeDraft;

    // Status feedback
    std::string statusMsg;
};

struct ExplorerAddResult {
    bool added = false;
    int compId = 0;
    std::string description;
};

// Opens the explorer (optionally focusing the search input, e.g., Ctrl+K).
void openComponentExplorer(ComponentExplorerState &state, bool focusSearch = true);

// Renders the Component Library Explorer window. Returns add result if user added a part to the simulator.
ExplorerAddResult renderComponentExplorer(ComponentExplorerState &state, CircuitSimulator *sim);

} // namespace bopcore

