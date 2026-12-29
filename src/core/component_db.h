#pragma once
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
    DbPartSummary getCatalogPart(const std::string& partKey);
    std::vector<std::string> getCatalogCategories();

    DbThermalSpec getThermalSpec(const std::string& partKeyOrName);
    DbSpiceModel getSpiceModel(const std::string& library, const std::string& part);
    DbSpiceModel findSpiceModelByName(const std::string& partName);
    std::vector<DbPinInfo> getKiCadPins(const std::string& library, const std::string& symbol);
    DbPowerType getPowerStdType(const std::string& typeName);
    DbFemmMaterial getFemmMaterial(const std::string& materialName);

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

