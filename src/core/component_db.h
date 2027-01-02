#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct sqlite3;

namespace bopcore {

struct DbThermalSpec {
    bool found = false;
    std::string partKey;
    std::string sourceTable;
    std::string library;
    std::string partName;
    std::string package;
    double rthJa = 120.0;      // C/W
    double rthJc = 40.0;       // C/W
    double tjMaxC = 150.0;     // C
    double tAmbMinC = -40.0;   // C
    double tAmbMaxC = 85.0;    // C
    double pdMaxW = 0.5;       // W
    double vMaxV = 30.0;       // V
    double iMaxA = 1.0;        // A
    double thermalCap = 0.5;   // J/C
    std::string dataSource;
    std::string datasheetUrl;
};

struct DbSpiceModel {
    bool found = false;
    std::string library;
    std::string part;
    std::string category;
    int pinCount = 2;
    std::vector<std::string> pinNames;
    std::string spiceType;
    std::string spiceModelName;
    std::string ngspiceNetlist;
    std::string mnaClass;
    std::string mnaParamsJson;
};

struct DbPinInfo {
    std::string pinNumber;
    std::string pinName;
    std::string electricalType;
};

struct DbPowerType {
    bool found = false;
    std::string element; // "line", "trafo", "trafo3w"
    std::string typeName;
    double rOhmPerKm = 0.2;
    double xOhmPerKm = 0.1;
    double cNfPerKm = 10.0;
    double maxIKa = 0.5;
    double snMva = 0.4;
    double vnHvKv = 10.0;
    double vnLvKv = 0.4;
    double vkPercent = 4.0;
    double vkrPercent = 1.0;
    std::string rawJson;
};

struct DbFemmMaterial {
    bool found = false;
    std::string libraryFile;
    std::string material;
    double kx = 1.0;
    double ky = 1.0;
    double qv = 1.0;
    double cduct = 0.0;
    double muX = 1.0;
    double muY = 1.0;
    double hc = 0.0;
    std::string rawJson;
};

struct DbPartSummary {
    std::string partKey;     // e.g. "CORE:Resistor" or "SPICE:Diodes:1N4148"
    std::string sourceTable; // "core", "spice_models", "kicad_symbols", "stm32_limits", "boards", "power_std_types", "femm_materials", "openplc_boards", "xilinx7_fabric"
    std::string library;
    std::string name;
    std::string displayName;
    std::string description;
    std::string uiCategory;  // "Passives", "Power & Sources", "Semiconductors", "Analog ICs", "Digital Logic", "Actuators & I/O", "Power Grid", "MCU Interface"
    std::string mnaClass;    // e.g. "resistor", "diode", "bjt_npn", "mosfet_n", "opamp", "power_line", "mcu_device", etc.
    int pinCount = 2;
    std::vector<std::string> pinNames;
    double defaultValue = 0.0;
    std::string valueUnit;
    std::string valueLabel;
    bool hasEditableValue = false;
    std::string spicePrefix = "X";
    bool isCore = false;
    bool isVerified = false;
    std::string manufacturer;
    std::string package;
    double tjMaxC = 150.0;
    double rthJa = 120.0;
    double pdMaxW = 0.5;
};

struct DbStats {
    bool open = false;
    std::string dbPath;
    int kicadSymbols = 0;
    int kicadPins = 0;
    int spiceModels = 0;
    int spiceNormalized = 0;
    int boards = 0;
    int stm32Limits = 0;
    int svdDevices = 0;
    int svdPeripherals = 0;
    int espSocCaps = 0;
    int xilinx7Fabric = 0;
    int femmMaterials = 0;
    int openplcBoards = 0;
    int powerStdTypes = 0;
    int opendssProperties = 0;
    int thermalSpecs = 0;
    // SimReady schema counts
    int catalogCount = 0;
    int variantCount = 0;
    int specCount = 0;
    int packagePinCount = 0;
    int pinLimitCount = 0;
    int deratingPointCount = 0;
    int thermalNetworkCount = 0;
    int thermalTransientCount = 0;
    int soaPointCount = 0;
    int datasheetSourceCount = 0;
    int genericTemplateCount = 0;
    // Aggregated v2.1.0 external dataset counts
    int componentSourcesCount = 0;
    int supplierOffersCount = 0;
    int spiceMetadataCount = 0;
    int librepcbAssetsCount = 0;
    int svdRegistersCount = 0;
    int svdBitfieldsCount = 0;
};

struct DbSourceRecord {
    std::string sourceId;
    std::string sourceName;
    std::string sourceKind;
    std::string repositoryUrl;
    std::string licenseSpdx;
    std::string redistributionNotes;
    std::string acquisitionStatus;
    int recordCount = 0;
    std::string lastIngestedAt;
};

struct DbSupplierOffer {
    std::string supplier;
    std::string supplierPartNumber;
    std::string manufacturer;
    std::string mpn;
    std::string package;
    std::string category;
    std::string libraryType;
    bool isBasic = false;
    bool isPreferred = false;
    int stock = 0;
    std::string datasheetUrl;
    std::string attributesJson;
    std::string sourceId;
};

struct DbSpiceMetadata {
    bool found = false;
    std::string library;
    std::string part;
    std::string sourceId;
    std::string dialect;
    std::string modelKind;
    int pinCount = 0;
    std::string syntaxStatus;
    std::string simValidationStatus;
    std::string licenseNote;
};

struct DbDatasheetSource {
    std::string sourceId;
    std::string manufacturer;
    std::string documentTitle;
    std::string documentNumber;
    std::string revision;
    std::string publicationDate;
    std::string canonicalUrl;
    std::string documentKind;
    std::string verifiedAccessDate;
    std::string sourceNotes;
};

struct DbVariant {
    std::string variantId;
    std::string canonicalPartNumber;
    std::string orderablePartNumber;
    std::string manufacturer;
    std::string package;
    int pinCount = 0;
    std::string exactPartScope;
    std::string sourceId;
    std::string pinMapStatus;
    std::string verificationStatus;
    std::string verifiedOn;
    std::string notes;
};

struct DbSpecification {
    int specId = 0;
    std::string variantId;
    std::string parameterCode;
    std::string parameterName;
    std::optional<double> valueNum;
    std::optional<double> minValue;
    std::optional<double> maxValue;
    std::string unit;
    std::string valueQualifier;
    std::string ratingClass;
    std::string scope;
    std::string testConditions;
    std::optional<double> ambientTempC;
    std::optional<double> caseTempC;
    std::optional<double> leadTempC;
    std::optional<double> junctionTempC;
    std::optional<double> pulseDurationS;
    std::optional<double> dutyCyclePct;
    std::string sourceId;
    std::string sourcePage;
    std::string sourceSection;
    std::string notes;
};

struct DbPackagePin {
    std::string variantId;
    std::string pinNumber;
    std::string pinName;
    std::string function;
    std::string electricalType;
    bool isExposedPad = false;
    std::string sourceId;
    std::string sourcePage;
};

struct DbPinLimit {
    int pinLimitId = 0;
    std::string variantId;
    std::string pinNumber;
    std::string pinName;
    std::string parameterCode;
    std::optional<double> valueNum;
    std::optional<double> minValue;
    std::optional<double> maxValue;
    std::string unit;
    std::string ratingClass;
    std::string testConditions;
    std::string sourceId;
    std::string sourcePage;
    std::string notes;
    std::optional<double> pulseDurationS;
    std::optional<double> dutyCyclePct;
    std::optional<double> ambientTempC;
    std::optional<double> caseTempC;
    std::optional<double> junctionTempC;
    std::string referenceNode;
    std::string pulseShape;
    std::string sourceMethod;
};

struct DbThermalNetworkElement {
    int thermalNetworkId = 0;
    std::string variantId;
    std::string networkType;
    int networkOrder = 0;
    double resistanceCPerW = 0.0;
    double capacitanceJPerC = 0.0;
    std::optional<double> timeConstantS;
    std::string referenceNode;
    std::string testConditions;
    std::string sourceId;
    std::string sourcePage;
    std::string notes;
    std::string coefficientOrigin;
};

struct DbThermalTransientPoint {
    std::string variantId;
    std::string curveId;
    double timeS = 0.0;
    double zthCPerW = 0.0;
    std::optional<double> pulseDutyPct;
    std::optional<double> initialTempC;
    std::string boundaryCondition;
    std::string sourceId;
    std::string sourcePage;
    std::string notes;
    std::string sourceMethod;
    std::string modelExpression;
};

struct DbDeratingPoint {
    std::string variantId;
    std::string curveId;
    std::string xParameter;
    double xValue = 0.0;
    std::string xUnit;
    std::string yParameter;
    double yValue = 0.0;
    std::string yUnit;
    std::string testConditions;
    std::string sourceId;
    std::string sourcePage;
    std::string notes;
    std::string formulaExpression;
    std::string sourceMethod;
};

struct DbSoaPoint {
    std::string variantId;
    std::string curveId;
    std::optional<double> pulseWidthS;
    double drainCollectorVoltageV = 0.0;
    double currentA = 0.0;
    std::optional<double> caseTempC;
    std::optional<double> dutyCyclePct;
    std::string curveKind;
    std::string sourceId;
    std::string sourcePage;
    std::string notes;
    std::string sourceFigure;
    std::string pointOrigin;
    std::optional<double> coordinateUncertaintyPct;
    std::string pulseShape;
};

struct DbSimulationSuitability {
    bool hasElectricalSpecs = false;
    bool hasThermalMetrics = false;
    bool hasThermalRcNetwork = false;
    bool hasThermalTransient = false;
    bool hasDerating = false;
    bool hasPinLimits = false;
    bool hasSoaNumeric = false;
    bool hasSpiceModel = false;
    int variantCount = 0;
};

enum class SearchScope {
    All = 0,
    GenericModels,
    ManufacturerParts,
    VerifiedOnly
};

struct DbSearchFilter {
    std::string query;
    SearchScope scope = SearchScope::All;
    std::string category = "ALL";      // ui_category or "ALL"
    std::string mnaClass;              // optional subfamily/class filter
    std::string packageContains;       // optional package text filter
    bool hasSpiceOnly = false;
    bool verifiedOnly = false;
    std::optional<double> minVoltageV; // e.g., VDS / VRRM min
    std::optional<double> minCurrentA; // e.g., ID / IF min
    std::optional<double> maxRdsOnOhm; // e.g., RDS(on) max
    int limit = 150;
};

struct DbFullRatings {
    bool found = false;
    std::string partKey;
    std::string sourceTable;
    std::string library;
    std::string partName;
    std::string uiCategory;
    std::string mnaClass;
    std::string package;
    bool isGeneric = false;

    // General electrical & thermal
    std::optional<double> pAvgW, iPeakA, iRmsA, vPeakV, vRmsV;
    std::optional<double> tAmbMinC, tAmbMaxC, pMaxW, tMaxC;
    std::optional<double> rthJaCPerW, rthJcCPerW, thermalDeratingWPerC;
    std::optional<double> vMaxWorkingV, surgePulsePowerW;
    std::optional<double> pivOrVbrV, vForwardDropV;

    // MOSFET
    std::optional<double> vDssV, vGsThV, vGsMaxV, rDsOnOhm, swTurnOnNs, swTurnOffNs, eAsMj;
    std::string soaNotes;

    // Diode / Rectifier / Zener
    std::optional<double> iFA, iFsmA;

    // Transformer
    std::optional<double> trafoVaRating, priCurrentLimitA, secCurrentLimitA, bSatTesla, voltSecondVs, dielectricBreakdownV;
    std::string insulationClass;

    // Inductor
    std::optional<double> iSatA, iRmsThermalA, dcrOhm;

    // Capacitor
    std::optional<double> capRatedDcV, capRatedAcV, capIRippleA, capEsrOhm, capSelfHeatDtC;

    // Fuse
    std::optional<double> fuseAmpRatingA, fuseI2tA2s, fuseBreakingCapA;

    // Potentiometer
    std::optional<double> potMaxWiperIA, potTrackPowerW;
    std::string potTaperType;

    // Variable Capacitor
    std::optional<double> varcapBreakdownV, varcapMaxRfIA;

    // Relay / Switch
    std::optional<double> relayContactIAcA, relayContactIDcA, relayMaxSwV, relayCoilNomV, relayCoilPowerW, relayContactROhm, relayInrushWeldIA;

    // Connector / Wire, Crystal, Optocoupler, Regulator, Battery/Supercap, TVS/Varistor, Thermistor
    std::optional<double> wireAmpacityA;
    std::optional<double> xtalMaxDriveUw;
    std::optional<double> optoIFA, optoVCeoV, optoIsolationVrms;
    std::optional<double> regVDoV;
    std::optional<double> batMaxDischargeCRate, batMaxDischargeA, batInternalROhm;
    std::optional<double> tvsVClampV, tvsIPpA;
    std::optional<double> thermDissConstMwPerC;

    std::string dataSource;
    std::string notes;
};

struct DbGenericTemplate {
    std::string templateId;
    std::string displayName;
    std::string category;
    std::string mnaClass;
    std::string description;
    std::string defaultParamsJson;
};

struct DbMcuSpec {
    bool found = false;
    std::string mcuId, name, aliases, vendor, family, core, archGroup;
    int bitWidth = 32;
    double clockMhz = 0.0, clockMaxMhz = 0.0;
    int flashKb = 0, sramKb = 0;
    double vddMinV = 0.0, vddMaxV = 0.0, vddNomV = 0.0;
    double tAmbMinC = -40.0, tAmbMaxC = 85.0, tJMaxC = 125.0;
    double tThrottleWarnC = 85.0, tThrottleStartC = 95.0, tThermalShutdownC = 125.0;
    double rthJaCPerW = 55.0, rthJcCPerW = 18.0, pdMaxW = 1.0;
    std::string engineName;
    int emulationTier = 1;
    bool hasFpu = false, hasDsp = false, hasMpu = false;
    std::string interruptController;
    int maxIrqCount = 0;
    std::string operatingModes;
    int spsrCount = 0;
    bool hasIftmBitfield = false;
    std::string svdUrl, peripherals, notes;
};

struct DbMcuRegister {
    std::string mcuId, archFamily, regName, fullName, category, addressOrAccess;
    int bitWidth = 32;
    std::string resetValue, accessPerm, bitfieldsJson, bankedOrShared, modesPrivilege, sideEffects, status, docReference;
};

struct DbMcuMemoryRegion {
    std::string mcuId, regionName, baseAddr, accessPerm, description;
    int64_t sizeBytes = 0;
};

struct DbMcuInterrupt {
    std::string mcuId, controller, vectorName, vectorAddrOrNum, enableReg, pendingReg, priorityReg, clearMechanism, notes;
};

struct DbMcuStartupCode {
    bool found = false;
    std::string mcuId, startupFile, language, resetVector, entrySymbol, linkerOrigin, sourceRepo, startupCode;
};

class ComponentDatabase {
public:
    static ComponentDatabase& instance();

    bool open(const std::string& explicitPath = "");
    void close();
    bool isOpen() const { return db_ != nullptr; }
    std::string dbPath() const { return dbPath_; }

    DbStats stats();
    std::vector<DbPartSummary> searchParts(const std::string& query,
                                           const std::string& sourceFilter = "ALL",
                                           int limit = 100);
    std::vector<DbPartSummary> searchPartsAdvanced(const DbSearchFilter& filter);
    DbPartSummary getCatalogPart(const std::string& partKey);
    std::vector<std::string> getCatalogCategories();
    std::vector<std::string> getSubfamiliesForCategory(const std::string& category);

    // SimReady verified variant & provenance queries
    std::vector<DbVariant> getAllVerifiedVariants();
    std::vector<DbVariant> getVariantsForPart(const std::string& partNameOrId);
    DbVariant getVariantById(const std::string& variantId);
    bool isPartVerified(const std::string& partName);
    std::vector<DbSpecification> getSpecifications(const std::string& variantId);
    std::vector<DbPackagePin> getPackagePins(const std::string& variantId);
    std::vector<DbPinLimit> getPinLimits(const std::string& variantId);
    std::vector<DbThermalNetworkElement> getThermalNetworks(const std::string& variantId);
    std::vector<DbThermalTransientPoint> getThermalTransients(const std::string& variantId, int maxPoints = 200);
    std::vector<DbDeratingPoint> getDeratingPoints(const std::string& variantId);
    std::vector<DbSoaPoint> getSoaPoints(const std::string& variantId);
    std::vector<DbDatasheetSource> getDatasheetSources();
    DbDatasheetSource getDatasheetSource(const std::string& sourceId);
    DbSimulationSuitability getSimulationSuitability(const std::string& variantId, const std::string& partName = "");

    DbThermalSpec getThermalSpec(const std::string& partKeyOrName);
    DbSpiceModel getSpiceModel(const std::string& library, const std::string& part);
    DbSpiceModel findSpiceModelByName(const std::string& partName);
    std::vector<DbPinInfo> getKiCadPins(const std::string& library, const std::string& symbol);
    DbPowerType getPowerStdType(const std::string& typeName);
    DbFemmMaterial getFemmMaterial(const std::string& materialName);

    DbFullRatings getFullRatings(const std::string& partKeyOrName);
    std::vector<DbGenericTemplate> getGenericTemplates();
    DbMcuSpec getMcuSpec(const std::string& mcuId);
    std::vector<DbMcuSpec> getAllMcuSpecs();
    std::vector<DbMcuRegister> getMcuRegisters(const std::string& mcuId);
    std::vector<DbMcuMemoryRegion> getMcuMemoryMap(const std::string& mcuId);
    std::vector<DbMcuInterrupt> getMcuInterrupts(const std::string& mcuId);
    DbMcuStartupCode getMcuStartupCode(const std::string& mcuId);

    // v2.1.0 aggregated source, supplier & SPICE metadata queries
    std::vector<DbSourceRecord> getComponentSources();
    std::vector<DbSupplierOffer> getSupplierOffersForPart(const std::string& mpnOrPartKey, int limit = 10);
    DbSpiceMetadata getSpiceMetadata(const std::string& library, const std::string& part);

    static std::string findDatabasePath();

private:
    ComponentDatabase() = default;
    ~ComponentDatabase();
    ComponentDatabase(const ComponentDatabase&) = delete;
    ComponentDatabase& operator=(const ComponentDatabase&) = delete;

    sqlite3* db_ = nullptr;
    std::string dbPath_;
};

} // namespace bopcore

