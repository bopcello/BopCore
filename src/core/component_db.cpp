#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "component_db.h"
#include "../../third_party/sqlite3/sqlite3.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace bopcore {

namespace {

struct StmtGuard {
    sqlite3_stmt* stmt = nullptr;
    ~StmtGuard() {
        if (stmt) sqlite3_finalize(stmt);
    }
};

std::string colStr(sqlite3_stmt* s, int col) {
    const unsigned char* txt = sqlite3_column_text(s, col);
    return txt ? reinterpret_cast<const char*>(txt) : "";
}

double colDbl(sqlite3_stmt* s, int col, double def = 0.0) {
    if (sqlite3_column_type(s, col) == SQLITE_NULL) return def;
    return sqlite3_column_double(s, col);
}

int colInt(sqlite3_stmt* s, int col, int def = 0) {
    if (sqlite3_column_type(s, col) == SQLITE_NULL) return def;
    return sqlite3_column_int(s, col);
}

bool fileExistsDb(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::string getExeDirDb() {
    char buf[MAX_PATH]{};
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string p(buf);
    size_t sl = p.find_last_of("\\/");
    return (sl != std::string::npos) ? p.substr(0, sl) : ".";
}

std::vector<std::string> parseJsonStringArray(const std::string& json) {
    std::vector<std::string> out;
    bool inStr = false;
    std::string cur;
    for (size_t i = 0; i < json.size(); ++i) {
        char c = json[i];
        if (c == '"' && (i == 0 || json[i - 1] != '\\')) {
            if (inStr) {
                out.push_back(cur);
                cur.clear();
            }
            inStr = !inStr;
        } else if (inStr) {
            cur.push_back(c);
        }
    }
    return out;
}

double extractJsonNumber(const std::string& json, const std::string& key, double def = 0.0) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return def;
    size_t colon = json.find(':', pos + pat.size());
    if (colon == std::string::npos) return def;
    size_t i = colon + 1;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '"')) ++i;
    if (i >= json.size()) return def;
    char* endPtr = nullptr;
    double val = std::strtod(json.c_str() + i, &endPtr);
    return (endPtr != json.c_str() + i) ? val : def;
}

int queryCount(sqlite3* db, const char* table) {
    StmtGuard g;
    std::string sql = std::string("SELECT COUNT(*) FROM \"") + table + "\"";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &g.stmt, nullptr) != SQLITE_OK) return 0;
    if (sqlite3_step(g.stmt) == SQLITE_ROW) return sqlite3_column_int(g.stmt, 0);
    return 0;
}

} // namespace

ComponentDatabase& ComponentDatabase::instance() {
    static ComponentDatabase inst;
    if (!inst.isOpen()) inst.open();
    return inst;
}

ComponentDatabase::~ComponentDatabase() {
    close();
}

std::string ComponentDatabase::findDatabasePath() {
    std::string exeDir = getExeDirDb();
    std::vector<std::string> cands = {
        "component_database\\components.sqlite",
        "..\\component_database\\components.sqlite",
        exeDir + "\\component_database\\components.sqlite",
        exeDir + "\\..\\component_database\\components.sqlite",
        "d:\\experiments\\bopcore\\component_database\\components.sqlite"
    };
    for (const auto& c : cands) {
        if (fileExistsDb(c)) return c;
    }
    return "";
}

bool ComponentDatabase::open(const std::string& explicitPath) {
    if (db_) return true;
    std::string path = explicitPath.empty() ? findDatabasePath() : explicitPath;
    if (path.empty() || !fileExistsDb(path)) return false;
    if (sqlite3_open_v2(path.c_str(), &db_, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        if (db_) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        return false;
    }
    dbPath_ = path;
    return true;
}

void ComponentDatabase::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
    dbPath_.clear();
}

DbStats ComponentDatabase::stats() {
    DbStats s;
    if (!db_) open();
    if (!db_) return s;
    s.open = true;
    s.dbPath = dbPath_;
    s.kicadSymbols = queryCount(db_, "kicad_symbols");
    s.kicadPins = queryCount(db_, "kicad_pins");
    s.spiceModels = queryCount(db_, "spice_models");
    s.spiceNormalized = queryCount(db_, "component_spice_normalized");
    s.boards = queryCount(db_, "boards");
    s.stm32Limits = queryCount(db_, "stm32_limits");
    s.svdDevices = queryCount(db_, "svd_devices");
    s.svdPeripherals = queryCount(db_, "svd_peripherals");
    s.espSocCaps = queryCount(db_, "esp_soc_caps");
    s.xilinx7Fabric = queryCount(db_, "xilinx7_fabric");
    s.femmMaterials = queryCount(db_, "femm_materials");
    s.openplcBoards = queryCount(db_, "openplc_boards");
    s.powerStdTypes = queryCount(db_, "power_std_types");
    s.opendssProperties = queryCount(db_, "opendss_properties");
    s.thermalSpecs = 0;
    s.catalogCount = queryCount(db_, "component_catalog");
    s.variantCount = queryCount(db_, "component_variants");
    s.specCount = queryCount(db_, "component_specifications");
    s.packagePinCount = queryCount(db_, "component_package_pins");
    s.pinLimitCount = queryCount(db_, "component_pin_limits");
    s.deratingPointCount = queryCount(db_, "component_derating_points");
    s.thermalNetworkCount = queryCount(db_, "component_thermal_networks");
    s.thermalTransientCount = queryCount(db_, "component_thermal_transient_points");
    s.soaPointCount = queryCount(db_, "component_soa_points");
    s.datasheetSourceCount = queryCount(db_, "datasheet_sources");
    s.genericTemplateCount = queryCount(db_, "generic_component_templates");
    s.componentSourcesCount = queryCount(db_, "component_sources");
    s.supplierOffersCount = queryCount(db_, "component_supplier_offers");
    s.spiceMetadataCount = queryCount(db_, "component_spice_metadata");
    s.librepcbAssetsCount = queryCount(db_, "component_librepcb_assets");
    s.svdRegistersCount = queryCount(db_, "svd_registers");
    s.svdBitfieldsCount = queryCount(db_, "svd_bitfields");
    return s;
}

namespace {

DbPartSummary rowToCatalogPart(sqlite3_stmt* s,
                               std::vector<std::string> (*parseArr)(const std::string&)) {
    DbPartSummary p;
    p.partKey = colStr(s, 0);
    p.sourceTable = colStr(s, 1);
    p.library = colStr(s, 2);
    p.name = colStr(s, 3);
    p.displayName = colStr(s, 4);
    p.description = colStr(s, 5);
    p.uiCategory = colStr(s, 6);
    p.mnaClass = colStr(s, 7);
    p.pinCount = std::clamp(colInt(s, 8, 2), 1, 16);
    p.pinNames = parseArr(colStr(s, 9));
    p.defaultValue = colDbl(s, 10, 0.0);
    p.valueUnit = colStr(s, 11);
    p.valueLabel = colStr(s, 12);
    p.hasEditableValue = (colInt(s, 13, 0) != 0);
    p.spicePrefix = colStr(s, 14);
    p.isCore = (colInt(s, 15, 0) != 0);
    p.tjMaxC = colDbl(s, 16, 150.0);
    p.rthJa = colDbl(s, 17, 120.0);
    p.pdMaxW = colDbl(s, 18, 0.5);
    return p;
}

} // namespace

std::vector<std::string> ComponentDatabase::getCatalogCategories() {
    std::vector<std::string> cats;
    if (!db_) open();
    if (db_) {
        StmtGuard g;
        const char* sql =
            "SELECT ui_category FROM component_catalog "
            "GROUP BY ui_category ORDER BY MIN(sort_order) ASC, ui_category ASC";
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            while (sqlite3_step(g.stmt) == SQLITE_ROW) {
                std::string c = colStr(g.stmt, 0);
                if (!c.empty()) cats.push_back(std::move(c));
            }
        }
    }
    if (cats.empty()) {
        cats = {"Passives", "Power & Sources", "Semiconductors", "Analog ICs",
                "Digital Logic", "Actuators & I/O", "Power Grid", "MCU Interface"};
    }
    return cats;
}

DbPartSummary ComponentDatabase::getCatalogPart(const std::string& partKey) {
    DbPartSummary p;
    if (!db_) open();
    if (!db_ || partKey.empty()) return p;
    StmtGuard g;
    const char* sql =
        "SELECT part_key, source_table, library, name, display_name, COALESCE(description,''), "
        "ui_category, mna_class, pin_count, pin_names_json, default_value, COALESCE(value_unit,''), "
        "COALESCE(value_label,''), has_editable_value, COALESCE(spice_prefix,'X'), is_core, "
        "tj_max_c, rth_ja_c_per_w, pd_max_w "
        "FROM component_catalog WHERE part_key = ?1 OR name = ?1 "
        "ORDER BY CASE WHEN part_key = ?1 THEN 0 ELSE 1 END, is_core DESC LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, partKey.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            return rowToCatalogPart(g.stmt, parseJsonStringArray);
        }
    }
    return p;
}

std::vector<DbPartSummary> ComponentDatabase::searchParts(const std::string& query,
                                                          const std::string& sourceFilter,
                                                          int limit) {
    std::vector<DbPartSummary> out;
    if (!db_) open();
    if (!db_) return out;

    std::string like = "%" + query + "%";
    bool all = (sourceFilter.empty() || sourceFilter == "ALL" || sourceFilter == "All");

    // 0. Unified component_catalog (contains all Core + 29k+ DB parts categorized by ui_category)
    bool isLegacySrc = (sourceFilter == "SPICE" || sourceFilter == "POWER" ||
                        sourceFilter == "MCU" || sourceFilter == "BOARD" ||
                        sourceFilter == "MATERIAL" || sourceFilter == "PLC_FPGA" ||
                        sourceFilter == "KICAD");
    if (!isLegacySrc) {
        StmtGuard g;
        const char* sqlAll =
            "SELECT part_key, source_table, library, name, display_name, COALESCE(description,''), "
            "ui_category, mna_class, pin_count, pin_names_json, default_value, COALESCE(value_unit,''), "
            "COALESCE(value_label,''), has_editable_value, COALESCE(spice_prefix,'X'), is_core, "
            "tj_max_c, rth_ja_c_per_w, pd_max_w "
            "FROM component_catalog "
            "WHERE (?1 = '' OR name LIKE ?2 OR display_name LIKE ?2 OR library LIKE ?2 OR description LIKE ?2 OR mna_class LIKE ?2) "
            "ORDER BY is_core DESC, sort_order ASC, name ASC LIMIT ?3";
        const char* sqlCat =
            "SELECT part_key, source_table, library, name, display_name, COALESCE(description,''), "
            "ui_category, mna_class, pin_count, pin_names_json, default_value, COALESCE(value_unit,''), "
            "COALESCE(value_label,''), has_editable_value, COALESCE(spice_prefix,'X'), is_core, "
            "tj_max_c, rth_ja_c_per_w, pd_max_w "
            "FROM component_catalog "
            "WHERE ui_category = ?4 AND (?1 = '' OR name LIKE ?2 OR display_name LIKE ?2 OR library LIKE ?2 OR description LIKE ?2 OR mna_class LIKE ?2) "
            "ORDER BY is_core DESC, sort_order ASC, name ASC LIMIT ?3";
        const char* sql = all ? sqlAll : sqlCat;
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g.stmt, 1, query.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(g.stmt, 2, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g.stmt, 3, limit);
            if (!all) {
                sqlite3_bind_text(g.stmt, 4, sourceFilter.c_str(), -1, SQLITE_TRANSIENT);
            }
            while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                out.push_back(rowToCatalogPart(g.stmt, parseJsonStringArray));
            }
            return out;
        }
    }

    // Fallback: legacy per-table queries if component_catalog is absent or legacy filter used

    // 1. SPICE Normalized Models (prioritized because they have full simulation netlists)
    if (all || sourceFilter == "SPICE") {
        StmtGuard g;
        const char* sql =
            "SELECT n.library, n.part, COALESCE(m.description,''), n.mna_class, n.pin_count "
            "FROM component_spice_normalized n "
            "LEFT JOIN spice_models m ON m.library=n.library AND m.part=n.part "
            "WHERE n.part LIKE ?1 OR n.library LIKE ?1 OR m.description LIKE ?1 OR n.mna_class LIKE ?1 "
            "LIMIT ?2";
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g.stmt, 1, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g.stmt, 2, limit);
            while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                DbPartSummary p;
                p.sourceTable = "spice_models";
                p.library = colStr(g.stmt, 0);
                p.name = colStr(g.stmt, 1);
                p.partKey = "SPICE:" + p.library + ":" + p.name;
                p.description = colStr(g.stmt, 2);
                p.mnaClass = colStr(g.stmt, 3);
                p.pinCount = colInt(g.stmt, 4, 2);
                out.push_back(std::move(p));
            }
        }
    }

    // 2. Power Standard Types (pandapower lines & transformers)
    if ((all || sourceFilter == "POWER") && static_cast<int>(out.size()) < limit) {
        StmtGuard g;
        const char* sql =
            "SELECT element, type_name, parameters_json FROM power_std_types "
            "WHERE type_name LIKE ?1 OR element LIKE ?1 LIMIT ?2";
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g.stmt, 1, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g.stmt, 2, limit - static_cast<int>(out.size()));
            while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                DbPartSummary p;
                p.sourceTable = "power_std_types";
                p.library = colStr(g.stmt, 0);
                p.name = colStr(g.stmt, 1);
                p.partKey = "POWER:" + p.library + ":" + p.name;
                p.description = "Power Grid " + p.library + " (" + colStr(g.stmt, 2).substr(0, 60) + ")";
                p.mnaClass = (p.library == "line") ? "power_line" : "power_trafo";
                p.pinCount = (p.library == "trafo3w") ? 3 : 2;
                p.tjMaxC = 90.0;
                p.rthJa = 2.5;
                p.pdMaxW = 50000.0;
                out.push_back(std::move(p));
            }
        }
    }

    // 3. STM32 Limits (MCUs)
    if ((all || sourceFilter == "MCU") && static_cast<int>(out.size()) < limit) {
        StmtGuard g;
        const char* sql =
            "SELECT family, part, core, max_mhz, flash_kb, ram_kb, temp_max_c FROM stm32_limits "
            "WHERE part LIKE ?1 OR family LIKE ?1 LIMIT ?2";
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g.stmt, 1, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g.stmt, 2, limit - static_cast<int>(out.size()));
            while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                DbPartSummary p;
                p.sourceTable = "stm32_limits";
                p.library = colStr(g.stmt, 0);
                p.name = colStr(g.stmt, 1);
                p.partKey = "STM32:" + p.name;
                p.description = colStr(g.stmt, 2) + " " + colStr(g.stmt, 3) + "MHz " + colStr(g.stmt, 4) + "KB";
                p.mnaClass = "mcu_device";
                p.pinCount = 4;
                p.tjMaxC = colDbl(g.stmt, 6, 85.0) + 20.0;
                p.rthJa = 52.0;
                p.pdMaxW = 1.0;
                out.push_back(std::move(p));
            }
        }
    }

    // 4. PlatformIO Boards
    if ((all || sourceFilter == "BOARD") && static_cast<int>(out.size()) < limit) {
        StmtGuard g;
        const char* sql =
            "SELECT platform, board_id, name, mcu FROM boards "
            "WHERE board_id LIKE ?1 OR name LIKE ?1 OR mcu LIKE ?1 LIMIT ?2";
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g.stmt, 1, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g.stmt, 2, limit - static_cast<int>(out.size()));
            while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                DbPartSummary p;
                p.sourceTable = "boards";
                p.library = colStr(g.stmt, 0);
                p.name = colStr(g.stmt, 1);
                p.partKey = "BOARD:" + p.library + ":" + p.name;
                p.description = colStr(g.stmt, 2) + " (" + colStr(g.stmt, 3) + ")";
                p.mnaClass = "mcu_board";
                p.pinCount = 4;
                p.tjMaxC = 105.0;
                p.rthJa = 35.0;
                p.pdMaxW = 5.0;
                out.push_back(std::move(p));
            }
        }
    }

    // 5. FEMM Materials
    if ((all || sourceFilter == "MATERIAL") && static_cast<int>(out.size()) < limit) {
        StmtGuard g;
        const char* sql =
            "SELECT library_file, material, properties_json FROM femm_materials "
            "WHERE material LIKE ?1 OR library_file LIKE ?1 LIMIT ?2";
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g.stmt, 1, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g.stmt, 2, limit - static_cast<int>(out.size()));
            while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                DbPartSummary p;
                p.sourceTable = "femm_materials";
                p.library = colStr(g.stmt, 0);
                p.name = colStr(g.stmt, 1);
                p.partKey = "FEMM:" + p.library + ":" + p.name;
                p.description = "FEMM Material (" + p.library + ")";
                p.mnaClass = "femm_core";
                p.pinCount = 2;
                p.tjMaxC = 200.0;
                p.rthJa = 10.0;
                p.pdMaxW = 100.0;
                out.push_back(std::move(p));
            }
        }
    }

    // 6. OpenPLC & Xilinx 7 FPGA
    if ((all || sourceFilter == "PLC_FPGA") && static_cast<int>(out.size()) < limit) {
        StmtGuard g;
        const char* sql =
            "SELECT platform, board FROM openplc_boards WHERE board LIKE ?1 OR platform LIKE ?1 LIMIT ?2";
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g.stmt, 1, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g.stmt, 2, limit - static_cast<int>(out.size()));
            while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                DbPartSummary p;
                p.sourceTable = "openplc_boards";
                p.library = colStr(g.stmt, 0);
                p.name = colStr(g.stmt, 1);
                p.partKey = "PLC:" + p.library + ":" + p.name;
                p.description = "OpenPLC Target (" + p.library + ")";
                p.mnaClass = "plc_module";
                p.pinCount = 4;
                p.tjMaxC = 85.0;
                p.rthJa = 25.0;
                p.pdMaxW = 15.0;
                out.push_back(std::move(p));
            }
        }
        StmtGuard g2;
        const char* sql2 =
            "SELECT family, fabric, lut6, bram36, dsp48 FROM xilinx7_fabric WHERE fabric LIKE ?1 OR family LIKE ?1 LIMIT ?2";
        if (sqlite3_prepare_v2(db_, sql2, -1, &g2.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g2.stmt, 1, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g2.stmt, 2, limit - static_cast<int>(out.size()));
            while (sqlite3_step(g2.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                DbPartSummary p;
                p.sourceTable = "xilinx7_fabric";
                p.library = colStr(g2.stmt, 0);
                p.name = colStr(g2.stmt, 1);
                p.partKey = "FPGA:" + p.library + ":" + p.name;
                p.description = "FPGA LUT6=" + colStr(g2.stmt, 2) + " BRAM=" + colStr(g2.stmt, 3) + " DSP=" + colStr(g2.stmt, 4);
                p.mnaClass = "fpga_fabric";
                p.pinCount = 4;
                p.tjMaxC = 100.0;
                p.rthJa = 18.0;
                p.pdMaxW = 20.0;
                out.push_back(std::move(p));
            }
        }
    }

    // 7. KiCad Symbols (20,724 parts)
    if ((all || sourceFilter == "KICAD") && static_cast<int>(out.size()) < limit) {
        StmtGuard g;
        const char* sql =
            "SELECT k.library, k.symbol, COALESCE(k.description,''), COALESCE(k.pin_count,2) "
            "FROM kicad_symbols k "
            "WHERE k.symbol LIKE ?1 OR k.library LIKE ?1 OR k.description LIKE ?1 "
            "LIMIT ?2";
        if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(g.stmt, 1, like.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(g.stmt, 2, limit - static_cast<int>(out.size()));
            while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < limit) {
                DbPartSummary p;
                p.sourceTable = "kicad_symbols";
                p.library = colStr(g.stmt, 0);
                p.name = colStr(g.stmt, 1);
                p.partKey = "KICAD:" + p.library + ":" + p.name;
                p.description = colStr(g.stmt, 2);
                p.mnaClass = "kicad_symbol";
                p.pinCount = std::clamp(colInt(g.stmt, 3, 2), 1, 4);
                out.push_back(std::move(p));
            }
        }
    }

    return out;
}

DbThermalSpec ComponentDatabase::getThermalSpec(const std::string& partKeyOrName) {
    DbThermalSpec spec;
    if (!db_) open();
    if (!db_ || partKeyOrName.empty()) return spec;

    // Extract base part name if caller passed "SRC:LIB:PART"
    std::string lookup = partKeyOrName;
    size_t colon = lookup.rfind(':');
    if (colon != std::string::npos && colon + 1 < lookup.size()) {
        lookup = lookup.substr(colon + 1);
    }

    auto variants = getVariantsForPart(lookup);
    if (variants.empty()) {
        variants = getVariantsForPart(partKeyOrName);
    }
    if (variants.empty()) return spec;

    const auto& v = variants.front();
    auto specs = getSpecifications(v.variantId);
    spec.found = true;
    spec.partKey = v.variantId;
    spec.sourceTable = "component_variants";
    spec.library = v.manufacturer;
    spec.partName = v.canonicalPartNumber;
    spec.package = v.package;
    spec.dataSource = v.verificationStatus + " (" + v.sourceId + ")";
    auto src = getDatasheetSource(v.sourceId);
    spec.datasheetUrl = src.canonicalUrl;

    for (const auto& sp : specs) {
        double val = sp.valueNum.has_value() ? *sp.valueNum : (sp.maxValue.has_value() ? *sp.maxValue : 0.0);
        if (!sp.valueNum.has_value() && !sp.maxValue.has_value()) continue;
        std::string code = sp.parameterCode;
        if (code == "RTH_JA" || code == "R_TH_JA" || code == "RTHJA") spec.rthJa = val;
        else if (code == "RTH_JC" || code == "RTH_JC_TOP" || code == "R_TH_JC" || code == "RTHJC") spec.rthJc = val;
        else if (code == "TJ_MAX" || code == "TJ") spec.tjMaxC = val;
        else if (code == "PD_MAX" || code == "PD" || code == "PTOT") spec.pdMaxW = val;
        else if (code == "VDS" || code == "VDSS" || code == "VRRM" || code == "VR" || code == "VCES") {
            if (val > spec.vMaxV) spec.vMaxV = val;
        } else if (code == "ID" || code == "ID_CONT" || code == "IC" || code == "IF_CONT" || code == "IF_AV") {
            if (val > spec.iMaxA) spec.iMaxA = val;
        }
    }
    return spec;
}

DbSpiceModel ComponentDatabase::getSpiceModel(const std::string& library, const std::string& part) {
    DbSpiceModel m;
    if (!db_) open();
    if (!db_) return m;

    StmtGuard g;
    const char* sql =
        "SELECT library, part, category, pin_count, pin_names_json, spice_type, "
        "spice_model_name, ngspice_netlist, mna_class, mna_params_json "
        "FROM component_spice_normalized WHERE library = ?1 AND part = ?2 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, library.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(g.stmt, 2, part.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            m.found = true;
            m.library = colStr(g.stmt, 0);
            m.part = colStr(g.stmt, 1);
            m.category = colStr(g.stmt, 2);
            m.pinCount = colInt(g.stmt, 3, 2);
            m.pinNames = parseJsonStringArray(colStr(g.stmt, 4));
            m.spiceType = colStr(g.stmt, 5);
            m.spiceModelName = colStr(g.stmt, 6);
            m.ngspiceNetlist = colStr(g.stmt, 7);
            m.mnaClass = colStr(g.stmt, 8);
            m.mnaParamsJson = colStr(g.stmt, 9);
        }
    }
    return m;
}

DbSpiceModel ComponentDatabase::findSpiceModelByName(const std::string& partName) {
    DbSpiceModel m;
    if (!db_) open();
    if (!db_ || partName.empty()) return m;

    StmtGuard g;
    const char* sql =
        "SELECT library, part, category, pin_count, pin_names_json, spice_type, "
        "spice_model_name, ngspice_netlist, mna_class, mna_params_json "
        "FROM component_spice_normalized WHERE part = ?1 OR part LIKE ?2 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        std::string like = "%" + partName + "%";
        sqlite3_bind_text(g.stmt, 1, partName.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(g.stmt, 2, like.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            m.found = true;
            m.library = colStr(g.stmt, 0);
            m.part = colStr(g.stmt, 1);
            m.category = colStr(g.stmt, 2);
            m.pinCount = colInt(g.stmt, 3, 2);
            m.pinNames = parseJsonStringArray(colStr(g.stmt, 4));
            m.spiceType = colStr(g.stmt, 5);
            m.spiceModelName = colStr(g.stmt, 6);
            m.ngspiceNetlist = colStr(g.stmt, 7);
            m.mnaClass = colStr(g.stmt, 8);
            m.mnaParamsJson = colStr(g.stmt, 9);
        }
    }
    return m;
}

std::vector<DbPinInfo> ComponentDatabase::getKiCadPins(const std::string& library, const std::string& symbol) {
    std::vector<DbPinInfo> pins;
    if (!db_) open();
    if (!db_) return pins;

    StmtGuard g;
    const char* sql =
        "SELECT pin_number, pin_name, electrical_type FROM kicad_pins "
        "WHERE library = ?1 AND symbol = ?2 LIMIT 64";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, library.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(g.stmt, 2, symbol.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            pins.push_back({colStr(g.stmt, 0), colStr(g.stmt, 1), colStr(g.stmt, 2)});
        }
    }
    return pins;
}

DbPowerType ComponentDatabase::getPowerStdType(const std::string& typeName) {
    DbPowerType p;
    if (!db_) open();
    if (!db_) return p;

    StmtGuard g;
    const char* sql = "SELECT element, type_name, parameters_json FROM power_std_types WHERE type_name = ?1 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, typeName.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            p.found = true;
            p.element = colStr(g.stmt, 0);
            p.typeName = colStr(g.stmt, 1);
            p.rawJson = colStr(g.stmt, 2);
            p.rOhmPerKm = extractJsonNumber(p.rawJson, "r_ohm_per_km", 0.2);
            p.xOhmPerKm = extractJsonNumber(p.rawJson, "x_ohm_per_km", 0.1);
            p.cNfPerKm = extractJsonNumber(p.rawJson, "c_nf_per_km", 10.0);
            p.maxIKa = extractJsonNumber(p.rawJson, "max_i_ka", 0.5);
            p.snMva = extractJsonNumber(p.rawJson, "sn_mva", 0.4);
            p.vnHvKv = extractJsonNumber(p.rawJson, "vn_hv_kv", 10.0);
            p.vnLvKv = extractJsonNumber(p.rawJson, "vn_lv_kv", 0.4);
            p.vkPercent = extractJsonNumber(p.rawJson, "vk_percent", 4.0);
            p.vkrPercent = extractJsonNumber(p.rawJson, "vkr_percent", 1.0);
        }
    }
    return p;
}

DbFemmMaterial ComponentDatabase::getFemmMaterial(const std::string& materialName) {
    DbFemmMaterial m;
    if (!db_) open();
    if (!db_) return m;

    StmtGuard g;
    const char* sql = "SELECT library_file, material, properties_json FROM femm_materials WHERE material = ?1 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, materialName.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            m.found = true;
            m.libraryFile = colStr(g.stmt, 0);
            m.material = colStr(g.stmt, 1);
            m.rawJson = colStr(g.stmt, 2);
            m.kx = extractJsonNumber(m.rawJson, "kx", 1.0);
            m.ky = extractJsonNumber(m.rawJson, "ky", 1.0);
            m.qv = extractJsonNumber(m.rawJson, "qv", 1.0);
            m.cduct = extractJsonNumber(m.rawJson, "Cduct", 0.0);
            m.muX = extractJsonNumber(m.rawJson, "Mu_x", 1.0);
            m.muY = extractJsonNumber(m.rawJson, "Mu_y", 1.0);
            m.hc = extractJsonNumber(m.rawJson, "H_c", 0.0);
        }
    }
    return m;
}

static std::optional<double> colOptDbl(sqlite3_stmt* s, int col) {
    if (sqlite3_column_type(s, col) == SQLITE_NULL) return std::nullopt;
    return sqlite3_column_double(s, col);
}

DbFullRatings ComponentDatabase::getFullRatings(const std::string& partKeyOrName) {
    DbFullRatings r;
    if (!db_) open();
    if (!db_ || partKeyOrName.empty()) return r;

    std::string lookup = partKeyOrName;
    size_t colon = lookup.rfind(':');
    if (colon != std::string::npos && colon + 1 < lookup.size()) {
        lookup = lookup.substr(colon + 1);
    }

    auto variants = getVariantsForPart(lookup);
    if (variants.empty()) variants = getVariantsForPart(partKeyOrName);
    if (variants.empty()) return r;

    const auto& v = variants.front();
    auto specs = getSpecifications(v.variantId);
    r.found = true;
    r.partKey = v.variantId;
    r.sourceTable = "component_variants";
    r.library = v.manufacturer;
    r.partName = v.canonicalPartNumber;
    r.package = v.package;
    r.isGeneric = false;
    r.dataSource = v.verificationStatus + " (" + v.sourceId + ")";
    r.notes = v.notes;

    for (const auto& sp : specs) {
        std::optional<double> val = sp.valueNum.has_value() ? sp.valueNum : sp.maxValue;
        if (!val.has_value()) continue;
        const std::string& code = sp.parameterCode;
        if (code == "RTH_JA" || code == "R_TH_JA" || code == "RTHJA") r.rthJaCPerW = val;
        else if (code == "RTH_JC" || code == "RTH_JC_TOP" || code == "R_TH_JC" || code == "RTHJC") r.rthJcCPerW = val;
        else if (code == "TJ_MAX" || code == "TJ") r.tMaxC = val;
        else if (code == "PD_MAX" || code == "PD" || code == "PTOT") r.pMaxW = val;
        else if (code == "VDS" || code == "VDSS") { r.vDssV = val; r.vMaxWorkingV = val; }
        else if (code == "VGS" || code == "VGS_MAX") r.vGsMaxV = val;
        else if (code == "VGS_TH") r.vGsThV = val;
        else if (code == "RDS_ON" || code == "RDSON") r.rDsOnOhm = val;
        else if (code == "VRRM" || code == "VR") { r.pivOrVbrV = val; r.vMaxWorkingV = val; }
        else if (code == "IF_AV" || code == "IF_CONT") { r.iFA = val; r.iRmsA = val; }
        else if (code == "IFSM") { r.iFsmA = val; r.iPeakA = val; }
        else if (code == "ID" || code == "ID_CONT") r.iRmsA = val;
        else if (code == "IDM" || code == "ID_PULSE") r.iPeakA = val;
    }
    return r;
}

std::vector<DbGenericTemplate> ComponentDatabase::getGenericTemplates() {
    std::vector<DbGenericTemplate> out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sql = "SELECT template_id, display_name, category, mna_class, description, default_params_json FROM generic_component_templates ORDER BY template_id";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            out.push_back({colStr(g.stmt, 0), colStr(g.stmt, 1), colStr(g.stmt, 2),
                           colStr(g.stmt, 3), colStr(g.stmt, 4), colStr(g.stmt, 5)});
        }
    }
    return out;
}

DbMcuSpec ComponentDatabase::getMcuSpec(const std::string& mcuId) {
    DbMcuSpec m;
    if (!db_) open();
    if (!db_) return m;

    StmtGuard g;
    const char* sql = "SELECT mcu_id,name,aliases,vendor,family,core,arch_group,bit_width,clock_mhz,clock_max_mhz,flash_kb,sram_kb,"
                      "vdd_min_v,vdd_max_v,vdd_nom_v,t_amb_min_c,t_amb_max_c,t_j_max_c,t_throttle_warn_c,t_throttle_start_c,t_thermal_shutdown_c,"
                      "rth_ja_c_per_w,rth_jc_c_per_w,pd_max_w,engine_name,emulation_tier,has_fpu,has_dsp,has_mpu,"
                      "interrupt_controller,max_irq_count,operating_modes,spsr_count,has_iftm_bitfield,svd_url,peripherals,notes "
                      "FROM mcu_specs WHERE mcu_id = ?1 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, mcuId.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            int c = 0;
            m.found = true;
            m.mcuId = colStr(g.stmt, c++);
            m.name = colStr(g.stmt, c++);
            m.aliases = colStr(g.stmt, c++);
            m.vendor = colStr(g.stmt, c++);
            m.family = colStr(g.stmt, c++);
            m.core = colStr(g.stmt, c++);
            m.archGroup = colStr(g.stmt, c++);
            m.bitWidth = sqlite3_column_int(g.stmt, c++);
            m.clockMhz = sqlite3_column_double(g.stmt, c++);
            m.clockMaxMhz = sqlite3_column_double(g.stmt, c++);
            m.flashKb = sqlite3_column_int(g.stmt, c++);
            m.sramKb = sqlite3_column_int(g.stmt, c++);
            m.vddMinV = sqlite3_column_double(g.stmt, c++);
            m.vddMaxV = sqlite3_column_double(g.stmt, c++);
            m.vddNomV = sqlite3_column_double(g.stmt, c++);
            m.tAmbMinC = sqlite3_column_double(g.stmt, c++);
            m.tAmbMaxC = sqlite3_column_double(g.stmt, c++);
            m.tJMaxC = sqlite3_column_double(g.stmt, c++);
            m.tThrottleWarnC = sqlite3_column_double(g.stmt, c++);
            m.tThrottleStartC = sqlite3_column_double(g.stmt, c++);
            m.tThermalShutdownC = sqlite3_column_double(g.stmt, c++);
            m.rthJaCPerW = sqlite3_column_double(g.stmt, c++);
            m.rthJcCPerW = sqlite3_column_double(g.stmt, c++);
            m.pdMaxW = sqlite3_column_double(g.stmt, c++);
            m.engineName = colStr(g.stmt, c++);
            m.emulationTier = sqlite3_column_int(g.stmt, c++);
            m.hasFpu = sqlite3_column_int(g.stmt, c++) != 0;
            m.hasDsp = sqlite3_column_int(g.stmt, c++) != 0;
            m.hasMpu = sqlite3_column_int(g.stmt, c++) != 0;
            m.interruptController = colStr(g.stmt, c++);
            m.maxIrqCount = sqlite3_column_int(g.stmt, c++);
            m.operatingModes = colStr(g.stmt, c++);
            m.spsrCount = sqlite3_column_int(g.stmt, c++);
            m.hasIftmBitfield = sqlite3_column_int(g.stmt, c++) != 0;
            m.svdUrl = colStr(g.stmt, c++);
            m.peripherals = colStr(g.stmt, c++);
            m.notes = colStr(g.stmt, c++);
        }
    }
    return m;
}

std::vector<DbMcuSpec> ComponentDatabase::getAllMcuSpecs() {
    std::vector<DbMcuSpec> out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sql = "SELECT mcu_id,name,aliases,vendor,family,core,arch_group,bit_width,clock_mhz,clock_max_mhz,flash_kb,sram_kb,"
                      "vdd_min_v,vdd_max_v,vdd_nom_v,t_amb_min_c,t_amb_max_c,t_j_max_c,t_throttle_warn_c,t_throttle_start_c,t_thermal_shutdown_c,"
                      "rth_ja_c_per_w,rth_jc_c_per_w,pd_max_w,engine_name,emulation_tier,has_fpu,has_dsp,has_mpu,"
                      "interrupt_controller,max_irq_count,operating_modes,spsr_count,has_iftm_bitfield,svd_url,peripherals,notes "
                      "FROM mcu_specs ORDER BY name COLLATE NOCASE";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbMcuSpec m;
            int c = 0;
            m.found = true;
            m.mcuId = colStr(g.stmt, c++);
            m.name = colStr(g.stmt, c++);
            m.aliases = colStr(g.stmt, c++);
            m.vendor = colStr(g.stmt, c++);
            m.family = colStr(g.stmt, c++);
            m.core = colStr(g.stmt, c++);
            m.archGroup = colStr(g.stmt, c++);
            m.bitWidth = sqlite3_column_int(g.stmt, c++);
            m.clockMhz = sqlite3_column_double(g.stmt, c++);
            m.clockMaxMhz = sqlite3_column_double(g.stmt, c++);
            m.flashKb = sqlite3_column_int(g.stmt, c++);
            m.sramKb = sqlite3_column_int(g.stmt, c++);
            m.vddMinV = sqlite3_column_double(g.stmt, c++);
            m.vddMaxV = sqlite3_column_double(g.stmt, c++);
            m.vddNomV = sqlite3_column_double(g.stmt, c++);
            m.tAmbMinC = sqlite3_column_double(g.stmt, c++);
            m.tAmbMaxC = sqlite3_column_double(g.stmt, c++);
            m.tJMaxC = sqlite3_column_double(g.stmt, c++);
            m.tThrottleWarnC = sqlite3_column_double(g.stmt, c++);
            m.tThrottleStartC = sqlite3_column_double(g.stmt, c++);
            m.tThermalShutdownC = sqlite3_column_double(g.stmt, c++);
            m.rthJaCPerW = sqlite3_column_double(g.stmt, c++);
            m.rthJcCPerW = sqlite3_column_double(g.stmt, c++);
            m.pdMaxW = sqlite3_column_double(g.stmt, c++);
            m.engineName = colStr(g.stmt, c++);
            m.emulationTier = sqlite3_column_int(g.stmt, c++);
            m.hasFpu = sqlite3_column_int(g.stmt, c++) != 0;
            m.hasDsp = sqlite3_column_int(g.stmt, c++) != 0;
            m.hasMpu = sqlite3_column_int(g.stmt, c++) != 0;
            m.interruptController = colStr(g.stmt, c++);
            m.maxIrqCount = sqlite3_column_int(g.stmt, c++);
            m.operatingModes = colStr(g.stmt, c++);
            m.spsrCount = sqlite3_column_int(g.stmt, c++);
            m.hasIftmBitfield = sqlite3_column_int(g.stmt, c++) != 0;
            m.svdUrl = colStr(g.stmt, c++);
            m.peripherals = colStr(g.stmt, c++);
            m.notes = colStr(g.stmt, c++);
            out.push_back(std::move(m));
        }
    }
    return out;
}

std::vector<DbMcuRegister> ComponentDatabase::getMcuRegisters(const std::string& mcuId) {
    std::vector<DbMcuRegister> out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sql = "SELECT mcu_id,arch_family,reg_name,full_name,category,address_or_access,bit_width,reset_value,access_perm,bitfields_json,banked_or_shared,modes_privilege,side_effects,status,doc_reference FROM mcu_registers WHERE mcu_id = ?1 ORDER BY id";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, mcuId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbMcuRegister r;
            int c = 0;
            r.mcuId = colStr(g.stmt, c++);
            r.archFamily = colStr(g.stmt, c++);
            r.regName = colStr(g.stmt, c++);
            r.fullName = colStr(g.stmt, c++);
            r.category = colStr(g.stmt, c++);
            r.addressOrAccess = colStr(g.stmt, c++);
            r.bitWidth = sqlite3_column_int(g.stmt, c++);
            r.resetValue = colStr(g.stmt, c++);
            r.accessPerm = colStr(g.stmt, c++);
            r.bitfieldsJson = colStr(g.stmt, c++);
            r.bankedOrShared = colStr(g.stmt, c++);
            r.modesPrivilege = colStr(g.stmt, c++);
            r.sideEffects = colStr(g.stmt, c++);
            r.status = colStr(g.stmt, c++);
            r.docReference = colStr(g.stmt, c++);
            out.push_back(std::move(r));
        }
    }
    return out;
}

std::vector<DbMcuMemoryRegion> ComponentDatabase::getMcuMemoryMap(const std::string& mcuId) {
    std::vector<DbMcuMemoryRegion> out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sql = "SELECT mcu_id,region_name,base_addr,size_bytes,access_perm,description FROM mcu_memory_map WHERE mcu_id = ?1 ORDER BY id";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, mcuId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbMcuMemoryRegion r;
            r.mcuId = colStr(g.stmt, 0);
            r.regionName = colStr(g.stmt, 1);
            r.baseAddr = colStr(g.stmt, 2);
            r.sizeBytes = sqlite3_column_int64(g.stmt, 3);
            r.accessPerm = colStr(g.stmt, 4);
            r.description = colStr(g.stmt, 5);
            out.push_back(std::move(r));
        }
    }
    return out;
}

std::vector<DbMcuInterrupt> ComponentDatabase::getMcuInterrupts(const std::string& mcuId) {
    std::vector<DbMcuInterrupt> out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sql = "SELECT mcu_id,controller,vector_name,vector_addr_or_num,enable_reg,pending_reg,priority_reg,clear_mechanism,notes FROM mcu_interrupts WHERE mcu_id = ?1 ORDER BY id";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, mcuId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbMcuInterrupt it;
            it.mcuId = colStr(g.stmt, 0);
            it.controller = colStr(g.stmt, 1);
            it.vectorName = colStr(g.stmt, 2);
            it.vectorAddrOrNum = colStr(g.stmt, 3);
            it.enableReg = colStr(g.stmt, 4);
            it.pendingReg = colStr(g.stmt, 5);
            it.priorityReg = colStr(g.stmt, 6);
            it.clearMechanism = colStr(g.stmt, 7);
            it.notes = colStr(g.stmt, 8);
            out.push_back(std::move(it));
        }
    }
    return out;
}

DbMcuStartupCode ComponentDatabase::getMcuStartupCode(const std::string& mcuId) {
    DbMcuStartupCode out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sql =
        "SELECT mcu_id, startup_file, language, reset_vector, entry_symbol, "
        "linker_origin, source_repo, startup_code "
        "FROM mcu_startup_code WHERE mcu_id = ?1 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, mcuId.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            out.found = true;
            out.mcuId = colStr(g.stmt, 0);
            out.startupFile = colStr(g.stmt, 1);
            out.language = colStr(g.stmt, 2);
            out.resetVector = colStr(g.stmt, 3);
            out.entrySymbol = colStr(g.stmt, 4);
            out.linkerOrigin = colStr(g.stmt, 5);
            out.sourceRepo = colStr(g.stmt, 6);
            out.startupCode = colStr(g.stmt, 7);
        }
    }
    return out;
}

namespace {

std::string toLowerAsciiDb(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool containsIgnoreCaseDb(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return true;
    return toLowerAsciiDb(hay).find(toLowerAsciiDb(needle)) != std::string::npos;
}

DbVariant rowToVariant(sqlite3_stmt* s) {
    DbVariant v;
    int c = 0;
    v.variantId = colStr(s, c++);
    v.canonicalPartNumber = colStr(s, c++);
    v.orderablePartNumber = colStr(s, c++);
    v.manufacturer = colStr(s, c++);
    v.package = colStr(s, c++);
    v.pinCount = colInt(s, c++, 0);
    v.exactPartScope = colStr(s, c++);
    v.sourceId = colStr(s, c++);
    v.pinMapStatus = colStr(s, c++);
    v.verificationStatus = colStr(s, c++);
    v.verifiedOn = colStr(s, c++);
    v.notes = colStr(s, c++);
    return v;
}

// Parse engineering query hints like "10k resistor", "60V 30A MOSFET", "VDS > 100V", "RDS(on) < 50m", "TO-220"
struct ParsedQuery {
    std::vector<std::string> keywords;
    std::string inferredClass;
    std::string inferredPackage;
    std::optional<double> minVoltageV;
    std::optional<double> minCurrentA;
    std::optional<double> maxRdsOnOhm;
    bool wantsGenericHint = false;
    bool wantsValueHint = false;
    double parsedValue = 0.0;
    std::string parsedValueUnit;
};

ParsedQuery parseEngineeringQuery(const std::string& rawQuery) {
    ParsedQuery pq;
    std::string q = toLowerAsciiDb(rawQuery);
    if (q.empty()) return pq;

    // Package hints
    const char* pkgs[] = {"to-220", "to-247", "to-252", "dpak", "to-92", "soic-8", "soic-14",
                          "so-8", "so-14", "tssop-8", "tssop-14", "ssop-14", "vssop-8",
                          "pdip-8", "pdip-14", "dip-8", "tqfp-32", "tqfp", "qfn", "lfpak33",
                          "do-35", "do-41", "sot-23", "0603", "0805", "0402"};
    for (const char* pkg : pkgs) {
        if (q.find(pkg) != std::string::npos) {
            pq.inferredPackage = pkg;
            break;
        }
    }

    // Class / device type hints
    if (q.find("n-channel") != std::string::npos || q.find("nmos") != std::string::npos) {
        pq.inferredClass = "mosfet_n";
    } else if (q.find("p-channel") != std::string::npos || q.find("pmos") != std::string::npos) {
        pq.inferredClass = "mosfet_p";
    } else if (q.find("op-amp") != std::string::npos || q.find("opamp") != std::string::npos) {
        pq.inferredClass = "opamp";
    }

    // Tokenize loosely on whitespace & commas
    std::string tok;
    auto flushTok = [&](const std::string& t) {
        if (t.empty()) return;
        // Skip pure comparison words
        if (t == "with" || t == "low" || t == "high" || t == "for" || t == "and" || t == "the" ||
            t == "channel" || t == "power" || t == "n-channel" || t == "p-channel" ||
            t == "op-amp" || t == "opamp" || t == "vds" || t == "rds(on)" || t == "rdson" ||
            t == ">" || t == ">=" || t == "<" || t == "<=" || t == "=") {
            return;
        }
        // Check engineering value like 10k, 100uF, 60V, 30A, 50mΩ, 4.7k
        char* endp = nullptr;
        double num = std::strtod(t.c_str(), &endp);
        if (endp != t.c_str() && endp && *endp != '\0') {
            std::string unit(endp);
            double mult = 1.0;
            bool isEng = true;
            if (unit == "v" || unit == "volts" || unit == "volt") {
                pq.minVoltageV = num;
            } else if (unit == "a" || unit == "amp" || unit == "amps") {
                pq.minCurrentA = num;
            } else if (unit == "ma") {
                pq.minCurrentA = num * 1e-3;
            } else if (unit == "m" || unit == "mohm" || unit == "mr") {
                pq.maxRdsOnOhm = num * 1e-3;
            } else if (unit == "k" || unit == "kohm" || unit == "kr") {
                pq.wantsValueHint = true; pq.parsedValue = num * 1e3; pq.parsedValueUnit = "Ohm";
            } else if (unit == "meg" || unit == "mohms") {
                pq.wantsValueHint = true; pq.parsedValue = num * 1e6; pq.parsedValueUnit = "Ohm";
            } else if (unit == "r" || unit == "ohm" || unit == "ohms") {
                pq.wantsValueHint = true; pq.parsedValue = num; pq.parsedValueUnit = "Ohm";
            } else if (unit == "uf" || unit == "mf" || unit == "nf" || unit == "pf") {
                if (unit == "uf") mult = 1e-6;
                else if (unit == "mf") mult = 1e-3;
                else if (unit == "nf") mult = 1e-9;
                else if (unit == "pf") mult = 1e-12;
                pq.wantsValueHint = true; pq.parsedValue = num * mult; pq.parsedValueUnit = "F";
            } else if (unit == "uh" || unit == "mh" || unit == "nh") {
                if (unit == "uh") mult = 1e-6;
                else if (unit == "mh") mult = 1e-3;
                else if (unit == "nh") mult = 1e-9;
                pq.wantsValueHint = true; pq.parsedValue = num * mult; pq.parsedValueUnit = "H";
            } else {
                isEng = false;
            }
            if (isEng) return;
        }
        if (pq.inferredPackage == t) return;
        pq.keywords.push_back(t);
    };

    for (size_t i = 0; i <= q.size(); ++i) {
        char c = (i < q.size()) ? q[i] : ' ';
        if (c == ' ' || c == '\t' || c == ',' || c == ';') {
            flushTok(tok);
            tok.clear();
        } else {
            tok.push_back(c);
        }
    }
    if (pq.wantsValueHint) {
        for (const auto& kw : pq.keywords) {
            if (kw == "resistor" || kw == "res" || kw == "r" ||
                kw == "capacitor" || kw == "cap" || kw == "c" ||
                kw == "inductor" || kw == "ind" || kw == "l") {
                pq.wantsGenericHint = true;
            }
        }
    }
    return pq;
}

} // namespace

std::vector<std::string> ComponentDatabase::getSubfamiliesForCategory(const std::string& category) {
    std::vector<std::string> out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sqlAll =
        "SELECT mna_class FROM component_catalog WHERE mna_class IS NOT NULL AND mna_class != '' "
        "GROUP BY mna_class ORDER BY COUNT(*) DESC LIMIT 40";
    const char* sqlCat =
        "SELECT mna_class FROM component_catalog WHERE ui_category = ?1 AND mna_class IS NOT NULL AND mna_class != '' "
        "GROUP BY mna_class ORDER BY COUNT(*) DESC LIMIT 40";
    bool all = category.empty() || category == "ALL" || category == "All";
    if (sqlite3_prepare_v2(db_, all ? sqlAll : sqlCat, -1, &g.stmt, nullptr) == SQLITE_OK) {
        if (!all) sqlite3_bind_text(g.stmt, 1, category.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            std::string mc = colStr(g.stmt, 0);
            if (!mc.empty()) out.push_back(std::move(mc));
        }
    }
    return out;
}

std::vector<DbVariant> ComponentDatabase::getAllVerifiedVariants() {
    std::vector<DbVariant> out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sql =
        "SELECT variant_id, canonical_part_number, COALESCE(orderable_part_number,''), manufacturer, "
        "package, COALESCE(pin_count,0), COALESCE(exact_part_scope,''), source_id, pin_map_status, "
        "verification_status, verified_on, COALESCE(notes,'') "
        "FROM component_variants ORDER BY canonical_part_number ASC, package ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            out.push_back(rowToVariant(g.stmt));
        }
    }
    return out;
}

std::vector<DbVariant> ComponentDatabase::getVariantsForPart(const std::string& partNameOrId) {
    std::vector<DbVariant> out;
    if (!db_) open();
    if (!db_ || partNameOrId.empty()) return out;

    StmtGuard g;
    // Spec §3 #1 & §8 #4: Exact match only — never substring/prefix match across packages
    // (prevents 1N4148W inheriting DO-35 ratings or IRFZ44NS inheriting TO-220AB ratings).
    const char* sql =
        "SELECT variant_id, canonical_part_number, COALESCE(orderable_part_number,''), manufacturer, "
        "package, COALESCE(pin_count,0), COALESCE(exact_part_scope,''), source_id, pin_map_status, "
        "verification_status, verified_on, COALESCE(notes,'') "
        "FROM component_variants "
        "WHERE LOWER(variant_id) = LOWER(?1) "
        "   OR LOWER(canonical_part_number) = LOWER(?1) "
        "   OR LOWER(COALESCE(orderable_part_number,'')) = LOWER(?1) "
        "ORDER BY CASE WHEN LOWER(variant_id) = LOWER(?1) THEN 0 "
        "              WHEN LOWER(COALESCE(orderable_part_number,'')) = LOWER(?1) THEN 1 "
        "              ELSE 2 END, package ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, partNameOrId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            out.push_back(rowToVariant(g.stmt));
        }
    }
    return out;
}

DbVariant ComponentDatabase::getVariantById(const std::string& variantId) {
    DbVariant v;
    if (!db_) open();
    if (!db_ || variantId.empty()) return v;

    StmtGuard g;
    const char* sql =
        "SELECT variant_id, canonical_part_number, COALESCE(orderable_part_number,''), manufacturer, "
        "package, COALESCE(pin_count,0), COALESCE(exact_part_scope,''), source_id, pin_map_status, "
        "verification_status, verified_on, COALESCE(notes,'') "
        "FROM component_variants WHERE variant_id = ?1 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, variantId.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            return rowToVariant(g.stmt);
        }
    }
    return v;
}

bool ComponentDatabase::isPartVerified(const std::string& partName) {
    return !getVariantsForPart(partName).empty();
}

std::vector<DbSpecification> ComponentDatabase::getSpecifications(const std::string& variantId) {
    std::vector<DbSpecification> out;
    if (!db_) open();
    if (!db_ || variantId.empty()) return out;

    StmtGuard g;
    const char* sql =
        "SELECT spec_id, variant_id, parameter_code, parameter_name, value_num, min_value, max_value, "
        "COALESCE(unit,''), value_qualifier, rating_class, scope, COALESCE(test_conditions,''), "
        "ambient_temp_c, case_temp_c, lead_temp_c, junction_temp_c, pulse_duration_s, duty_cycle_pct, "
        "source_id, COALESCE(source_page,''), COALESCE(source_section,''), COALESCE(notes,'') "
        "FROM component_specifications WHERE variant_id = ?1 ORDER BY rating_class ASC, parameter_code ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, variantId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbSpecification sp;
            int c = 0;
            sp.specId = colInt(g.stmt, c++, 0);
            sp.variantId = colStr(g.stmt, c++);
            sp.parameterCode = colStr(g.stmt, c++);
            sp.parameterName = colStr(g.stmt, c++);
            sp.valueNum = colOptDbl(g.stmt, c++);
            sp.minValue = colOptDbl(g.stmt, c++);
            sp.maxValue = colOptDbl(g.stmt, c++);
            sp.unit = colStr(g.stmt, c++);
            sp.valueQualifier = colStr(g.stmt, c++);
            sp.ratingClass = colStr(g.stmt, c++);
            sp.scope = colStr(g.stmt, c++);
            sp.testConditions = colStr(g.stmt, c++);
            sp.ambientTempC = colOptDbl(g.stmt, c++);
            sp.caseTempC = colOptDbl(g.stmt, c++);
            sp.leadTempC = colOptDbl(g.stmt, c++);
            sp.junctionTempC = colOptDbl(g.stmt, c++);
            sp.pulseDurationS = colOptDbl(g.stmt, c++);
            sp.dutyCyclePct = colOptDbl(g.stmt, c++);
            sp.sourceId = colStr(g.stmt, c++);
            sp.sourcePage = colStr(g.stmt, c++);
            sp.sourceSection = colStr(g.stmt, c++);
            sp.notes = colStr(g.stmt, c++);
            out.push_back(std::move(sp));
        }
    }
    return out;
}

std::vector<DbPackagePin> ComponentDatabase::getPackagePins(const std::string& variantId) {
    std::vector<DbPackagePin> out;
    if (!db_) open();
    if (!db_ || variantId.empty()) return out;

    StmtGuard g;
    const char* sql =
        "SELECT variant_id, pin_number, pin_name, COALESCE(function,''), COALESCE(electrical_type,''), "
        "is_exposed_pad, source_id, COALESCE(source_page,'') "
        "FROM component_package_pins WHERE variant_id = ?1 "
        "ORDER BY CAST(pin_number AS INTEGER) ASC, pin_number ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, variantId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbPackagePin pp;
            pp.variantId = colStr(g.stmt, 0);
            pp.pinNumber = colStr(g.stmt, 1);
            pp.pinName = colStr(g.stmt, 2);
            pp.function = colStr(g.stmt, 3);
            pp.electricalType = colStr(g.stmt, 4);
            pp.isExposedPad = colInt(g.stmt, 5, 0) != 0;
            pp.sourceId = colStr(g.stmt, 6);
            pp.sourcePage = colStr(g.stmt, 7);
            out.push_back(std::move(pp));
        }
    }
    return out;
}

std::vector<DbPinLimit> ComponentDatabase::getPinLimits(const std::string& variantId) {
    std::vector<DbPinLimit> out;
    if (!db_) open();
    if (!db_ || variantId.empty()) return out;

    StmtGuard g;
    const char* sql =
        "SELECT pin_limit_id, variant_id, COALESCE(pin_number,''), COALESCE(pin_name,''), parameter_code, "
        "value_num, min_value, max_value, COALESCE(unit,''), rating_class, COALESCE(test_conditions,''), "
        "source_id, COALESCE(source_page,''), COALESCE(notes,''), pulse_duration_s, duty_cycle_pct, "
        "ambient_temp_c, case_temp_c, junction_temp_c, COALESCE(reference_node,''), COALESCE(pulse_shape,''), "
        "COALESCE(source_method,'') "
        "FROM component_pin_limits WHERE variant_id = ?1 ORDER BY pin_limit_id ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, variantId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbPinLimit pl;
            int c = 0;
            pl.pinLimitId = colInt(g.stmt, c++, 0);
            pl.variantId = colStr(g.stmt, c++);
            pl.pinNumber = colStr(g.stmt, c++);
            pl.pinName = colStr(g.stmt, c++);
            pl.parameterCode = colStr(g.stmt, c++);
            pl.valueNum = colOptDbl(g.stmt, c++);
            pl.minValue = colOptDbl(g.stmt, c++);
            pl.maxValue = colOptDbl(g.stmt, c++);
            pl.unit = colStr(g.stmt, c++);
            pl.ratingClass = colStr(g.stmt, c++);
            pl.testConditions = colStr(g.stmt, c++);
            pl.sourceId = colStr(g.stmt, c++);
            pl.sourcePage = colStr(g.stmt, c++);
            pl.notes = colStr(g.stmt, c++);
            pl.pulseDurationS = colOptDbl(g.stmt, c++);
            pl.dutyCyclePct = colOptDbl(g.stmt, c++);
            pl.ambientTempC = colOptDbl(g.stmt, c++);
            pl.caseTempC = colOptDbl(g.stmt, c++);
            pl.junctionTempC = colOptDbl(g.stmt, c++);
            pl.referenceNode = colStr(g.stmt, c++);
            pl.pulseShape = colStr(g.stmt, c++);
            pl.sourceMethod = colStr(g.stmt, c++);
            out.push_back(std::move(pl));
        }
    }
    return out;
}

std::vector<DbThermalNetworkElement> ComponentDatabase::getThermalNetworks(const std::string& variantId) {
    std::vector<DbThermalNetworkElement> out;
    if (!db_) open();
    if (!db_ || variantId.empty()) return out;

    StmtGuard g;
    const char* sql =
        "SELECT thermal_network_id, variant_id, network_type, network_order, resistance_c_per_w, "
        "capacitance_j_per_c, time_constant_s, COALESCE(reference_node,''), COALESCE(test_conditions,''), "
        "source_id, COALESCE(source_page,''), COALESCE(notes,''), COALESCE(coefficient_origin,'') "
        "FROM component_thermal_networks WHERE variant_id = ?1 ORDER BY network_order ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, variantId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbThermalNetworkElement el;
            int c = 0;
            el.thermalNetworkId = colInt(g.stmt, c++, 0);
            el.variantId = colStr(g.stmt, c++);
            el.networkType = colStr(g.stmt, c++);
            el.networkOrder = colInt(g.stmt, c++, 0);
            el.resistanceCPerW = colDbl(g.stmt, c++, 0.0);
            el.capacitanceJPerC = colDbl(g.stmt, c++, 0.0);
            el.timeConstantS = colOptDbl(g.stmt, c++);
            el.referenceNode = colStr(g.stmt, c++);
            el.testConditions = colStr(g.stmt, c++);
            el.sourceId = colStr(g.stmt, c++);
            el.sourcePage = colStr(g.stmt, c++);
            el.notes = colStr(g.stmt, c++);
            el.coefficientOrigin = colStr(g.stmt, c++);
            out.push_back(std::move(el));
        }
    }
    return out;
}

std::vector<DbThermalTransientPoint> ComponentDatabase::getThermalTransients(const std::string& variantId, int maxPoints) {
    std::vector<DbThermalTransientPoint> out;
    if (!db_) open();
    if (!db_ || variantId.empty()) return out;

    StmtGuard g;
    const char* sql =
        "SELECT variant_id, curve_id, time_s, zth_c_per_w, pulse_duty_pct, initial_temp_c, "
        "COALESCE(boundary_condition,''), source_id, COALESCE(source_page,''), COALESCE(notes,''), "
        "COALESCE(source_method,''), COALESCE(model_expression,'') "
        "FROM component_thermal_transient_points WHERE variant_id = ?1 ORDER BY curve_id ASC, time_s ASC LIMIT ?2";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, variantId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(g.stmt, 2, maxPoints);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbThermalTransientPoint pt;
            int c = 0;
            pt.variantId = colStr(g.stmt, c++);
            pt.curveId = colStr(g.stmt, c++);
            pt.timeS = colDbl(g.stmt, c++, 0.0);
            pt.zthCPerW = colDbl(g.stmt, c++, 0.0);
            pt.pulseDutyPct = colOptDbl(g.stmt, c++);
            pt.initialTempC = colOptDbl(g.stmt, c++);
            pt.boundaryCondition = colStr(g.stmt, c++);
            pt.sourceId = colStr(g.stmt, c++);
            pt.sourcePage = colStr(g.stmt, c++);
            pt.notes = colStr(g.stmt, c++);
            pt.sourceMethod = colStr(g.stmt, c++);
            pt.modelExpression = colStr(g.stmt, c++);
            out.push_back(std::move(pt));
        }
    }
    return out;
}

std::vector<DbDeratingPoint> ComponentDatabase::getDeratingPoints(const std::string& variantId) {
    std::vector<DbDeratingPoint> out;
    if (!db_) open();
    if (!db_ || variantId.empty()) return out;

    StmtGuard g;
    const char* sql =
        "SELECT variant_id, curve_id, x_parameter, x_value, x_unit, y_parameter, y_value, y_unit, "
        "COALESCE(test_conditions,''), source_id, COALESCE(source_page,''), COALESCE(notes,''), "
        "COALESCE(formula_expression,''), COALESCE(source_method,'') "
        "FROM component_derating_points WHERE variant_id = ?1 ORDER BY curve_id ASC, x_value ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, variantId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbDeratingPoint pt;
            int c = 0;
            pt.variantId = colStr(g.stmt, c++);
            pt.curveId = colStr(g.stmt, c++);
            pt.xParameter = colStr(g.stmt, c++);
            pt.xValue = colDbl(g.stmt, c++, 0.0);
            pt.xUnit = colStr(g.stmt, c++);
            pt.yParameter = colStr(g.stmt, c++);
            pt.yValue = colDbl(g.stmt, c++, 0.0);
            pt.yUnit = colStr(g.stmt, c++);
            pt.testConditions = colStr(g.stmt, c++);
            pt.sourceId = colStr(g.stmt, c++);
            pt.sourcePage = colStr(g.stmt, c++);
            pt.notes = colStr(g.stmt, c++);
            pt.formulaExpression = colStr(g.stmt, c++);
            pt.sourceMethod = colStr(g.stmt, c++);
            out.push_back(std::move(pt));
        }
    }
    return out;
}

std::vector<DbSoaPoint> ComponentDatabase::getSoaPoints(const std::string& variantId) {
    std::vector<DbSoaPoint> out;
    if (!db_) open();
    if (!db_ || variantId.empty()) return out;

    StmtGuard g;
    const char* sql =
        "SELECT variant_id, curve_id, pulse_width_s, drain_collector_voltage_v, current_a, "
        "case_temp_c, duty_cycle_pct, COALESCE(curve_kind,''), source_id, COALESCE(source_page,''), "
        "COALESCE(notes,''), COALESCE(source_figure,''), COALESCE(point_origin,''), "
        "coordinate_uncertainty_pct, COALESCE(pulse_shape,'') "
        "FROM component_soa_points WHERE variant_id = ?1 ORDER BY curve_id ASC, drain_collector_voltage_v ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, variantId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbSoaPoint pt;
            int c = 0;
            pt.variantId = colStr(g.stmt, c++);
            pt.curveId = colStr(g.stmt, c++);
            pt.pulseWidthS = colOptDbl(g.stmt, c++);
            pt.drainCollectorVoltageV = colDbl(g.stmt, c++, 0.0);
            pt.currentA = colDbl(g.stmt, c++, 0.0);
            pt.caseTempC = colOptDbl(g.stmt, c++);
            pt.dutyCyclePct = colOptDbl(g.stmt, c++);
            pt.curveKind = colStr(g.stmt, c++);
            pt.sourceId = colStr(g.stmt, c++);
            pt.sourcePage = colStr(g.stmt, c++);
            pt.notes = colStr(g.stmt, c++);
            pt.sourceFigure = colStr(g.stmt, c++);
            pt.pointOrigin = colStr(g.stmt, c++);
            pt.coordinateUncertaintyPct = colOptDbl(g.stmt, c++);
            pt.pulseShape = colStr(g.stmt, c++);
            out.push_back(std::move(pt));
        }
    }
    return out;
}

std::vector<DbDatasheetSource> ComponentDatabase::getDatasheetSources() {
    std::vector<DbDatasheetSource> out;
    if (!db_) open();
    if (!db_) return out;

    StmtGuard g;
    const char* sql =
        "SELECT source_id, manufacturer, document_title, COALESCE(document_number,''), "
        "COALESCE(revision,''), COALESCE(publication_date,''), canonical_url, "
        "document_kind, verified_access_date, COALESCE(source_notes,'') "
        "FROM datasheet_sources ORDER BY manufacturer ASC, document_title ASC";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbDatasheetSource s;
            int c = 0;
            s.sourceId = colStr(g.stmt, c++);
            s.manufacturer = colStr(g.stmt, c++);
            s.documentTitle = colStr(g.stmt, c++);
            s.documentNumber = colStr(g.stmt, c++);
            s.revision = colStr(g.stmt, c++);
            s.publicationDate = colStr(g.stmt, c++);
            s.canonicalUrl = colStr(g.stmt, c++);
            s.documentKind = colStr(g.stmt, c++);
            s.verifiedAccessDate = colStr(g.stmt, c++);
            s.sourceNotes = colStr(g.stmt, c++);
            out.push_back(std::move(s));
        }
    }
    return out;
}

DbDatasheetSource ComponentDatabase::getDatasheetSource(const std::string& sourceId) {
    DbDatasheetSource s;
    if (!db_) open();
    if (!db_ || sourceId.empty()) return s;

    StmtGuard g;
    const char* sql =
        "SELECT source_id, manufacturer, document_title, COALESCE(document_number,''), "
        "COALESCE(revision,''), COALESCE(publication_date,''), canonical_url, "
        "document_kind, verified_access_date, COALESCE(source_notes,'') "
        "FROM datasheet_sources WHERE source_id = ?1 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, sourceId.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            int c = 0;
            s.sourceId = colStr(g.stmt, c++);
            s.manufacturer = colStr(g.stmt, c++);
            s.documentTitle = colStr(g.stmt, c++);
            s.documentNumber = colStr(g.stmt, c++);
            s.revision = colStr(g.stmt, c++);
            s.publicationDate = colStr(g.stmt, c++);
            s.canonicalUrl = colStr(g.stmt, c++);
            s.documentKind = colStr(g.stmt, c++);
            s.verifiedAccessDate = colStr(g.stmt, c++);
            s.sourceNotes = colStr(g.stmt, c++);
        }
    }
    return s;
}

DbSimulationSuitability ComponentDatabase::getSimulationSuitability(const std::string& variantId,
                                                                    const std::string& partName) {
    DbSimulationSuitability suit;
    if (!db_) open();
    if (!db_) return suit;

    std::string targetVar = variantId;
    if (targetVar.empty() && !partName.empty()) {
        auto vars = getVariantsForPart(partName);
        suit.variantCount = static_cast<int>(vars.size());
        if (!vars.empty()) targetVar = vars.front().variantId;
    } else if (!targetVar.empty()) {
        suit.variantCount = 1;
    }

    if (!targetVar.empty()) {
        auto specs = getSpecifications(targetVar);
        suit.hasElectricalSpecs = !specs.empty();
        for (const auto& sp : specs) {
            if (sp.parameterCode.find("RTH") != std::string::npos ||
                sp.parameterCode.find("R_TH") != std::string::npos ||
                sp.parameterCode.find("PSI") != std::string::npos ||
                sp.parameterCode == "TJ_MAX" || sp.parameterCode == "TJ") {
                suit.hasThermalMetrics = true;
                break;
            }
        }
        suit.hasThermalRcNetwork = !getThermalNetworks(targetVar).empty();
        suit.hasThermalTransient = !getThermalTransients(targetVar, 1).empty();
        suit.hasDerating = !getDeratingPoints(targetVar).empty();
        suit.hasPinLimits = !getPinLimits(targetVar).empty();
        suit.hasSoaNumeric = !getSoaPoints(targetVar).empty();
    }

    std::string spiceLookup = partName;
    if (spiceLookup.empty() && !targetVar.empty()) {
        auto v = getVariantById(targetVar);
        spiceLookup = v.canonicalPartNumber;
    }
    if (!spiceLookup.empty()) {
        auto sm = findSpiceModelByName(spiceLookup);
        suit.hasSpiceModel = sm.found;
    }
    return suit;
}

std::vector<DbPartSummary> ComponentDatabase::searchPartsAdvanced(const DbSearchFilter& filter) {
    std::vector<DbPartSummary> out;
    if (!db_) open();
    if (!db_) return out;

    ParsedQuery pq = parseEngineeringQuery(filter.query);

    // Build list of verified canonical part names once for fast badge tagging
    std::unordered_map<std::string, DbVariant> verifiedByPart;
    for (const auto& v : getAllVerifiedVariants()) {
        std::string key = toLowerAsciiDb(v.canonicalPartNumber);
        if (verifiedByPart.find(key) == verifiedByPart.end()) {
            verifiedByPart[key] = v;
        }
    }

    auto findVerifiedMatch = [&](const std::string& name) -> const DbVariant* {
        std::string ln = toLowerAsciiDb(name);
        auto it = verifiedByPart.find(ln);
        if (it != verifiedByPart.end()) return &it->second;
        for (const auto& kv : verifiedByPart) {
            if (kv.first.size() >= 4 && (ln == kv.first || ln.find(kv.first) == 0 || kv.first.find(ln) == 0)) {
                return &kv.second;
            }
        }
        return nullptr;
    };

    // Fast path for VerifiedOnly scope: return exact datasheet-verified variants directly
    if (filter.scope == SearchScope::VerifiedOnly || filter.verifiedOnly) {
        auto vars = getAllVerifiedVariants();
        for (const auto& v : vars) {
            std::string hay = v.canonicalPartNumber + " " + v.orderablePartNumber + " " +
                              v.manufacturer + " " + v.package + " " + v.variantId + " " + v.notes;
            bool matchKw = true;
            for (const auto& kw : pq.keywords) {
                if (!containsIgnoreCaseDb(hay, kw)) { matchKw = false; break; }
            }
            if (!matchKw) continue;
            if (!filter.packageContains.empty() && !containsIgnoreCaseDb(v.package, filter.packageContains)) continue;
            if (!pq.inferredPackage.empty() && !containsIgnoreCaseDb(v.package, pq.inferredPackage)) continue;

            // Check numerical filters from component_specifications
            auto minV = filter.minVoltageV.has_value() ? filter.minVoltageV : pq.minVoltageV;
            auto minI = filter.minCurrentA.has_value() ? filter.minCurrentA : pq.minCurrentA;
            auto maxR = filter.maxRdsOnOhm.has_value() ? filter.maxRdsOnOhm : pq.maxRdsOnOhm;
            if (minV.has_value() || minI.has_value() || maxR.has_value()) {
                auto specs = getSpecifications(v.variantId);
                double bestV = -1.0, bestI = -1.0, bestR = 1e9;
                for (const auto& sp : specs) {
                    double val = sp.valueNum.has_value() ? *sp.valueNum : (sp.maxValue.has_value() ? *sp.maxValue : -1.0);
                    if (val < 0.0) continue;
                    std::string c = sp.parameterCode;
                    if (c == "VDS" || c == "VDSS" || c == "VRRM" || c == "VR" || c == "VCES") bestV = std::max(bestV, val);
                    if (c == "ID" || c == "ID_CONT" || c == "IC" || c == "IF_CONT" || c == "IF_AV") bestI = std::max(bestI, val);
                    if (c == "RDS_ON" || c == "RDSON") bestR = std::min(bestR, val);
                }
                if (minV.has_value() && bestV < *minV) continue;
                if (minI.has_value() && bestI < *minI) continue;
                if (maxR.has_value() && bestR > *maxR) continue;
            }

            DbPartSummary p;
            p.partKey = "VAR:" + v.variantId;
            p.sourceTable = "component_variants";
            p.library = v.manufacturer;
            p.name = v.canonicalPartNumber;
            p.displayName = v.canonicalPartNumber + " (" + v.package + ")";
            p.description = v.manufacturer + " | " + v.package + " | " + v.verificationStatus;
            p.uiCategory = "Verified";
            p.mnaClass = "verified_variant";
            p.pinCount = std::max(1, v.pinCount);
            p.isCore = false;
            p.isVerified = true;
            p.manufacturer = v.manufacturer;
            p.package = v.package;
            out.push_back(std::move(p));
            if (static_cast<int>(out.size()) >= filter.limit) break;
        }
        return out;
    }

    // Build dynamic SQL against component_catalog
    std::string sql =
        "SELECT part_key, source_table, library, name, display_name, COALESCE(description,''), "
        "ui_category, mna_class, pin_count, pin_names_json, default_value, COALESCE(value_unit,''), "
        "COALESCE(value_label,''), has_editable_value, COALESCE(spice_prefix,'X'), is_core, "
        "tj_max_c, rth_ja_c_per_w, pd_max_w "
        "FROM component_catalog WHERE 1=1";

    std::vector<std::string> binds;
    if (filter.scope == SearchScope::GenericModels) {
        sql += " AND is_core = 1";
    } else if (filter.scope == SearchScope::ManufacturerParts) {
        sql += " AND is_core = 0";
    }
    if (!filter.category.empty() && filter.category != "ALL" && filter.category != "All") {
        sql += " AND ui_category = ?";
        binds.push_back(filter.category);
    }
    std::string effectiveClass = !filter.mnaClass.empty() ? filter.mnaClass : pq.inferredClass;
    if (!effectiveClass.empty() && effectiveClass != "ALL") {
        sql += " AND mna_class = ?";
        binds.push_back(effectiveClass);
    }
    if (filter.hasSpiceOnly) {
        sql += " AND source_table = 'spice_models'";
    }
    if (!filter.packageContains.empty()) {
        sql += " AND (name LIKE ? OR display_name LIKE ? OR description LIKE ?)";
        std::string lk = "%" + filter.packageContains + "%";
        binds.push_back(lk); binds.push_back(lk); binds.push_back(lk);
    }
    for (const auto& kw : pq.keywords) {
        sql += " AND (name LIKE ? OR display_name LIKE ? OR library LIKE ? OR description LIKE ? OR mna_class LIKE ?)";
        std::string lk = "%" + kw + "%";
        binds.push_back(lk); binds.push_back(lk); binds.push_back(lk); binds.push_back(lk); binds.push_back(lk);
    }

    sql += " ORDER BY is_core DESC, sort_order ASC, name ASC LIMIT ?";

    StmtGuard g;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &g.stmt, nullptr) == SQLITE_OK) {
        int idx = 1;
        for (const auto& b : binds) {
            sqlite3_bind_text(g.stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
        }
        sqlite3_bind_int(g.stmt, idx, filter.limit);
        while (sqlite3_step(g.stmt) == SQLITE_ROW && static_cast<int>(out.size()) < filter.limit) {
            DbPartSummary p = rowToCatalogPart(g.stmt, parseJsonStringArray);
            if (p.isCore && pq.wantsValueHint && p.valueUnit == pq.parsedValueUnit) {
                p.defaultValue = pq.parsedValue;
            }
            if (!p.isCore) {
                if (const DbVariant* v = findVerifiedMatch(p.name)) {
                    p.isVerified = true;
                    p.manufacturer = v->manufacturer;
                    p.package = v->package;
                }
            }
            out.push_back(std::move(p));
        }
    }

    // If user typed a value + family like "10k resistor" and we're in All scope,
    // make sure the configurable generic resistor appears first even if no keyword matched.
    if (filter.scope == SearchScope::All && pq.wantsValueHint && pq.wantsGenericHint) {
        for (auto& p : out) {
            if (p.isCore && p.valueUnit == pq.parsedValueUnit) {
                p.defaultValue = pq.parsedValue;
            }
        }
    }
    return out;
}

std::vector<DbSourceRecord> ComponentDatabase::getComponentSources() {
    std::vector<DbSourceRecord> out;
    if (!db_) open();
    if (!db_) return out;
    StmtGuard g;
    const char* sql =
        "SELECT source_id, source_name, source_kind, COALESCE(repository_url,''), "
        "COALESCE(license_spdx,''), COALESCE(redistribution_notes,''), "
        "acquisition_status, record_count, COALESCE(last_ingested_at,'') "
        "FROM component_sources ORDER BY source_kind, source_id";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbSourceRecord r;
            r.sourceId = colStr(g.stmt, 0);
            r.sourceName = colStr(g.stmt, 1);
            r.sourceKind = colStr(g.stmt, 2);
            r.repositoryUrl = colStr(g.stmt, 3);
            r.licenseSpdx = colStr(g.stmt, 4);
            r.redistributionNotes = colStr(g.stmt, 5);
            r.acquisitionStatus = colStr(g.stmt, 6);
            r.recordCount = colInt(g.stmt, 7, 0);
            r.lastIngestedAt = colStr(g.stmt, 8);
            out.push_back(std::move(r));
        }
    }
    return out;
}

std::vector<DbSupplierOffer> ComponentDatabase::getSupplierOffersForPart(const std::string& mpnOrPartKey, int limit) {
    std::vector<DbSupplierOffer> out;
    if (!db_) open();
    if (!db_ || mpnOrPartKey.empty()) return out;
    StmtGuard g;
    const char* sql =
        "SELECT supplier, supplier_part_number, COALESCE(manufacturer,''), COALESCE(mpn,''), "
        "COALESCE(package,''), COALESCE(category,''), COALESCE(library_type,''), "
        "is_basic, is_preferred, COALESCE(stock,0), COALESCE(datasheet_url,''), "
        "COALESCE(attributes_json,'{}'), source_id "
        "FROM component_supplier_offers "
        "WHERE part_key = ? OR LOWER(mpn) LIKE LOWER(?) OR LOWER(supplier_part_number) = LOWER(?) "
        "ORDER BY is_basic DESC, is_preferred DESC, stock DESC LIMIT ?";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        std::string lk = "%" + mpnOrPartKey + "%";
        sqlite3_bind_text(g.stmt, 1, mpnOrPartKey.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(g.stmt, 2, lk.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(g.stmt, 3, mpnOrPartKey.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(g.stmt, 4, limit);
        while (sqlite3_step(g.stmt) == SQLITE_ROW) {
            DbSupplierOffer o;
            o.supplier = colStr(g.stmt, 0);
            o.supplierPartNumber = colStr(g.stmt, 1);
            o.manufacturer = colStr(g.stmt, 2);
            o.mpn = colStr(g.stmt, 3);
            o.package = colStr(g.stmt, 4);
            o.category = colStr(g.stmt, 5);
            o.libraryType = colStr(g.stmt, 6);
            o.isBasic = colInt(g.stmt, 7, 0) != 0;
            o.isPreferred = colInt(g.stmt, 8, 0) != 0;
            o.stock = colInt(g.stmt, 9, 0);
            o.datasheetUrl = colStr(g.stmt, 10);
            o.attributesJson = colStr(g.stmt, 11);
            o.sourceId = colStr(g.stmt, 12);
            out.push_back(std::move(o));
        }
    }
    return out;
}

DbSpiceMetadata ComponentDatabase::getSpiceMetadata(const std::string& library, const std::string& part) {
    DbSpiceMetadata m;
    if (!db_) open();
    if (!db_ || part.empty()) return m;
    StmtGuard g;
    const char* sql =
        "SELECT library, part, source_id, COALESCE(dialect,''), COALESCE(model_kind,''), "
        "COALESCE(pin_count,0), syntax_status, sim_validation_status, COALESCE(license_note,'') "
        "FROM component_spice_metadata WHERE library = ? AND part = ? LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, library.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(g.stmt, 2, part.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            m.found = true;
            m.library = colStr(g.stmt, 0);
            m.part = colStr(g.stmt, 1);
            m.sourceId = colStr(g.stmt, 2);
            m.dialect = colStr(g.stmt, 3);
            m.modelKind = colStr(g.stmt, 4);
            m.pinCount = colInt(g.stmt, 5, 0);
            m.syntaxStatus = colStr(g.stmt, 6);
            m.simValidationStatus = colStr(g.stmt, 7);
            m.licenseNote = colStr(g.stmt, 8);
        }
    }
    return m;
}

} // namespace bopcore

