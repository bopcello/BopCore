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
    s.thermalSpecs = queryCount(db_, "component_thermal_specs");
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
            "SELECT n.library, n.part, COALESCE(m.description,''), n.mna_class, n.pin_count, "
            "COALESCE(t.tj_max_c,150.0), COALESCE(t.rth_ja_c_per_w,120.0), COALESCE(t.pd_max_w,0.5) "
            "FROM component_spice_normalized n "
            "LEFT JOIN spice_models m ON m.library=n.library AND m.part=n.part "
            "LEFT JOIN component_thermal_specs t ON t.part_key = ('SPICE:' || n.library || ':' || n.part) "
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
                p.tjMaxC = colDbl(g.stmt, 5, 150.0);
                p.rthJa = colDbl(g.stmt, 6, 120.0);
                p.pdMaxW = colDbl(g.stmt, 7, 0.5);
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
            "SELECT k.library, k.symbol, COALESCE(k.description,''), COALESCE(k.pin_count,2), "
            "COALESCE(t.tj_max_c,150.0), COALESCE(t.rth_ja_c_per_w,120.0), COALESCE(t.pd_max_w,0.5) "
            "FROM kicad_symbols k "
            "LEFT JOIN component_thermal_specs t ON t.part_key = ('KICAD:' || k.library || ':' || k.symbol) "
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
                p.tjMaxC = colDbl(g.stmt, 4, 150.0);
                p.rthJa = colDbl(g.stmt, 5, 120.0);
                p.pdMaxW = colDbl(g.stmt, 6, 0.5);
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

    StmtGuard g;
    const char* sql =
        "SELECT part_key, source_table, library, part_name, package, "
        "rth_ja_c_per_w, rth_jc_c_per_w, tj_max_c, t_amb_min_c, t_amb_max_c, "
        "pd_max_w, v_max_v, i_max_a, thermal_cap_j_per_c, data_source, datasheet_url "
        "FROM component_thermal_specs "
        "WHERE part_key = ?1 OR part_name = ?1 OR part_name LIKE ?2 "
        "ORDER BY CASE WHEN part_key = ?1 THEN 0 WHEN part_name = ?1 THEN 1 ELSE 2 END "
        "LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        std::string like = "%" + partKeyOrName + "%";
        sqlite3_bind_text(g.stmt, 1, partKeyOrName.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(g.stmt, 2, like.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            spec.found = true;
            spec.partKey = colStr(g.stmt, 0);
            spec.sourceTable = colStr(g.stmt, 1);
            spec.library = colStr(g.stmt, 2);
            spec.partName = colStr(g.stmt, 3);
            spec.package = colStr(g.stmt, 4);
            spec.rthJa = colDbl(g.stmt, 5, 120.0);
            spec.rthJc = colDbl(g.stmt, 6, 40.0);
            spec.tjMaxC = colDbl(g.stmt, 7, 150.0);
            spec.tAmbMinC = colDbl(g.stmt, 8, -40.0);
            spec.tAmbMaxC = colDbl(g.stmt, 9, 85.0);
            spec.pdMaxW = colDbl(g.stmt, 10, 0.5);
            spec.vMaxV = colDbl(g.stmt, 11, 30.0);
            spec.iMaxA = colDbl(g.stmt, 12, 1.0);
            spec.thermalCap = colDbl(g.stmt, 13, 0.5);
            spec.dataSource = colStr(g.stmt, 14);
            spec.datasheetUrl = colStr(g.stmt, 15);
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
    if (!db_) return r;

    StmtGuard g;
    const char* sql =
        "SELECT part_key,source_table,library,part_name,ui_category,mna_class,package,is_generic,"
        "p_avg_w,i_peak_a,i_rms_a,v_peak_v,v_rms_v,t_amb_min_c,t_amb_max_c,p_max_w,t_max_c,"
        "rth_ja_c_per_w,rth_jc_c_per_w,thermal_derating_w_per_c,v_max_working_v,surge_pulse_power_w,"
        "piv_or_vbr_v,v_forward_drop_v,"
        "v_dss_v,v_gs_th_v,v_gs_max_v,r_ds_on_ohm,sw_turn_on_ns,sw_turn_off_ns,e_as_mj,soa_notes,"
        "i_f_a,i_fsm_a,"
        "trafo_va_rating,pri_current_limit_a,sec_current_limit_a,b_sat_tesla,volt_second_vs,insulation_class,dielectric_breakdown_v,"
        "i_sat_a,i_rms_thermal_a,dcr_ohm,"
        "cap_rated_dc_v,cap_rated_ac_v,cap_i_ripple_a,cap_esr_ohm,cap_self_heat_dt_c,"
        "fuse_amp_rating_a,fuse_i2t_a2s,fuse_breaking_cap_a,"
        "pot_max_wiper_i_a,pot_track_power_w,pot_taper_type,"
        "varcap_breakdown_v,varcap_max_rf_i_a,"
        "relay_contact_i_ac_a,relay_contact_i_dc_a,relay_max_sw_v,relay_coil_nom_v,relay_coil_power_w,relay_contact_r_ohm,relay_inrush_weld_i_a,"
        "wire_ampacity_a,xtal_max_drive_uw,opto_i_f_a,opto_v_ceo_v,opto_isolation_vrms,"
        "reg_v_do_v,bat_max_discharge_c_rate,bat_max_discharge_a,bat_internal_r_ohm,"
        "tvs_v_clamp_v,tvs_i_pp_a,therm_diss_const_mw_per_c,data_source,notes "
        "FROM component_full_ratings WHERE part_key = ?1 OR part_name = ?1 LIMIT 1";
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(g.stmt, 1, partKeyOrName.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(g.stmt) == SQLITE_ROW) {
            int c = 0;
            r.found = true;
            r.partKey = colStr(g.stmt, c++);
            r.sourceTable = colStr(g.stmt, c++);
            r.library = colStr(g.stmt, c++);
            r.partName = colStr(g.stmt, c++);
            r.uiCategory = colStr(g.stmt, c++);
            r.mnaClass = colStr(g.stmt, c++);
            r.package = colStr(g.stmt, c++);
            r.isGeneric = sqlite3_column_int(g.stmt, c++) != 0;
            r.pAvgW = colOptDbl(g.stmt, c++);
            r.iPeakA = colOptDbl(g.stmt, c++);
            r.iRmsA = colOptDbl(g.stmt, c++);
            r.vPeakV = colOptDbl(g.stmt, c++);
            r.vRmsV = colOptDbl(g.stmt, c++);
            r.tAmbMinC = colOptDbl(g.stmt, c++);
            r.tAmbMaxC = colOptDbl(g.stmt, c++);
            r.pMaxW = colOptDbl(g.stmt, c++);
            r.tMaxC = colOptDbl(g.stmt, c++);
            r.rthJaCPerW = colOptDbl(g.stmt, c++);
            r.rthJcCPerW = colOptDbl(g.stmt, c++);
            r.thermalDeratingWPerC = colOptDbl(g.stmt, c++);
            r.vMaxWorkingV = colOptDbl(g.stmt, c++);
            r.surgePulsePowerW = colOptDbl(g.stmt, c++);
            r.pivOrVbrV = colOptDbl(g.stmt, c++);
            r.vForwardDropV = colOptDbl(g.stmt, c++);
            r.vDssV = colOptDbl(g.stmt, c++);
            r.vGsThV = colOptDbl(g.stmt, c++);
            r.vGsMaxV = colOptDbl(g.stmt, c++);
            r.rDsOnOhm = colOptDbl(g.stmt, c++);
            r.swTurnOnNs = colOptDbl(g.stmt, c++);
            r.swTurnOffNs = colOptDbl(g.stmt, c++);
            r.eAsMj = colOptDbl(g.stmt, c++);
            r.soaNotes = colStr(g.stmt, c++);
            r.iFA = colOptDbl(g.stmt, c++);
            r.iFsmA = colOptDbl(g.stmt, c++);
            r.trafoVaRating = colOptDbl(g.stmt, c++);
            r.priCurrentLimitA = colOptDbl(g.stmt, c++);
            r.secCurrentLimitA = colOptDbl(g.stmt, c++);
            r.bSatTesla = colOptDbl(g.stmt, c++);
            r.voltSecondVs = colOptDbl(g.stmt, c++);
            r.insulationClass = colStr(g.stmt, c++);
            r.dielectricBreakdownV = colOptDbl(g.stmt, c++);
            r.iSatA = colOptDbl(g.stmt, c++);
            r.iRmsThermalA = colOptDbl(g.stmt, c++);
            r.dcrOhm = colOptDbl(g.stmt, c++);
            r.capRatedDcV = colOptDbl(g.stmt, c++);
            r.capRatedAcV = colOptDbl(g.stmt, c++);
            r.capIRippleA = colOptDbl(g.stmt, c++);
            r.capEsrOhm = colOptDbl(g.stmt, c++);
            r.capSelfHeatDtC = colOptDbl(g.stmt, c++);
            r.fuseAmpRatingA = colOptDbl(g.stmt, c++);
            r.fuseI2tA2s = colOptDbl(g.stmt, c++);
            r.fuseBreakingCapA = colOptDbl(g.stmt, c++);
            r.potMaxWiperIA = colOptDbl(g.stmt, c++);
            r.potTrackPowerW = colOptDbl(g.stmt, c++);
            r.potTaperType = colStr(g.stmt, c++);
            r.varcapBreakdownV = colOptDbl(g.stmt, c++);
            r.varcapMaxRfIA = colOptDbl(g.stmt, c++);
            r.relayContactIAcA = colOptDbl(g.stmt, c++);
            r.relayContactIDcA = colOptDbl(g.stmt, c++);
            r.relayMaxSwV = colOptDbl(g.stmt, c++);
            r.relayCoilNomV = colOptDbl(g.stmt, c++);
            r.relayCoilPowerW = colOptDbl(g.stmt, c++);
            r.relayContactROhm = colOptDbl(g.stmt, c++);
            r.relayInrushWeldIA = colOptDbl(g.stmt, c++);
            r.wireAmpacityA = colOptDbl(g.stmt, c++);
            r.xtalMaxDriveUw = colOptDbl(g.stmt, c++);
            r.optoIFA = colOptDbl(g.stmt, c++);
            r.optoVCeoV = colOptDbl(g.stmt, c++);
            r.optoIsolationVrms = colOptDbl(g.stmt, c++);
            r.regVDoV = colOptDbl(g.stmt, c++);
            r.batMaxDischargeCRate = colOptDbl(g.stmt, c++);
            r.batMaxDischargeA = colOptDbl(g.stmt, c++);
            r.batInternalROhm = colOptDbl(g.stmt, c++);
            r.tvsVClampV = colOptDbl(g.stmt, c++);
            r.tvsIPpA = colOptDbl(g.stmt, c++);
            r.thermDissConstMwPerC = colOptDbl(g.stmt, c++);
            r.dataSource = colStr(g.stmt, c++);
            r.notes = colStr(g.stmt, c++);
        }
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

} // namespace bopcore

