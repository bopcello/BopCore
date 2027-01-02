#include "db_resolver.h"

#include "../../third_party/sqlite3/sqlite3.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

namespace bopcore {
namespace v2 {

namespace {

struct StmtGuard {
    sqlite3_stmt* stmt = nullptr;
    ~StmtGuard() {
        if (stmt) sqlite3_finalize(stmt);
    }
};

std::string colStr(sqlite3_stmt* s, int idx) {
    const unsigned char* txt = sqlite3_column_text(s, idx);
    return txt ? reinterpret_cast<const char*>(txt) : std::string();
}

std::optional<double> colOptDbl(sqlite3_stmt* s, int idx) {
    if (sqlite3_column_type(s, idx) == SQLITE_NULL) return std::nullopt;
    return sqlite3_column_double(s, idx);
}

std::optional<int> colOptInt(sqlite3_stmt* s, int idx) {
    if (sqlite3_column_type(s, idx) == SQLITE_NULL) return std::nullopt;
    return sqlite3_column_int(s, idx);
}

std::optional<std::string> colOptStr(sqlite3_stmt* s, int idx) {
    if (sqlite3_column_type(s, idx) == SQLITE_NULL) return std::nullopt;
    return colStr(s, idx);
}

Lookup parseStatus(const std::string& st) {
    if (st == "published") return Lookup::Found;
    if (st == "not_published") return Lookup::NotPublished;
    if (st == "not_applicable") return Lookup::NotApplicable;
    if (st == "withheld") return Lookup::Withheld;
    return Lookup::NotResearched;
}

std::string formatDouble15(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.15g", v);
    return buf;
}

} // namespace

std::string CircuitCheckSummary::format() const {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%d checks passed, %d failed, %d not checked",
                  passed, failed, notChecked);
    return buf;
}

std::string normalizeMpn(const std::string& mpn) {
    std::string out;
    out.reserve(mpn.size());
    for (unsigned char ch : mpn) {
        if (std::isalnum(ch)) {
            out.push_back(static_cast<char>(std::toupper(ch)));
        }
    }
    return out;
}

std::string canonicalConditionSignature(const Conditions& conditions) {
    if (conditions.empty()) return "";
    std::string sig;
    bool first = true;
    for (const auto& kv : conditions) {
        if (!first) sig.push_back(';');
        first = false;
        sig += kv.first;
        sig.push_back('=');
        if (kv.second.num.has_value()) {
            sig += formatDouble15(*kv.second.num);
        } else if (kv.second.text.has_value()) {
            sig += *kv.second.text;
        }
    }
    return sig;
}

const char* ratingClassToString(RatingClass rc) {
    switch (rc) {
        case RatingClass::AbsMax:      return "abs_max";
        case RatingClass::Recommended: return "recommended";
        case RatingClass::Electrical:  return "electrical";
        case RatingClass::Switching:   return "switching";
        case RatingClass::Thermal:     return "thermal";
        case RatingClass::Mechanical:  return "mechanical";
    }
    return "electrical";
}

const char* lookupToString(Lookup l) {
    switch (l) {
        case Lookup::Found:         return "Found";
        case Lookup::NotPublished:  return "NotPublished";
        case Lookup::NotApplicable: return "NotApplicable";
        case Lookup::NotResearched: return "NotResearched";
        case Lookup::Withheld:      return "Withheld";
        case Lookup::OutOfRange:    return "OutOfRange";
        case Lookup::Conflict:      return "Conflict";
    }
    return "NotResearched";
}

const char* verdictToString(Verdict v) {
    switch (v) {
        case Verdict::Ok:         return "Ok";
        case Verdict::Violated:   return "Violated";
        case Verdict::NotChecked: return "NotChecked";
    }
    return "NotChecked";
}

Verdict check(double simulated, const Limit& limit) {
    // Spec §5 Rule 3:
    // check returns NotChecked unless lookup is Found or Conflict.
    if (limit.lookup != Lookup::Found && limit.lookup != Lookup::Conflict) {
        return Verdict::NotChecked;
    }

    bool hasBound = limit.min.has_value() || limit.max.has_value();
    if (!hasBound) {
        return Verdict::NotChecked;
    }

    bool violated = false;
    if (limit.max.has_value() && simulated > *limit.max) violated = true;
    if (limit.min.has_value() && simulated < *limit.min) violated = true;

    if (violated) {
        return Verdict::Violated;
    }

    // Spec §5 Rule 3: A tier 0 or 1 limit may produce Violated, never Ok.
    if (limit.tier < 2) {
        return Verdict::NotChecked;
    }
    return Verdict::Ok;
}

std::optional<double> allowedPowerFreeAir(std::optional<double> tjMaxC,
                                          std::optional<double> tAmbC,
                                          std::optional<double> rthJaKPerW) {
    if (!tjMaxC || !tAmbC || !rthJaKPerW) return std::nullopt;
    if (*rthJaKPerW <= 0.0) return std::nullopt;
    double dt = *tjMaxC - *tAmbC;
    if (dt <= 0.0) return 0.0;
    return dt / *rthJaKPerW;
}

std::optional<double> allowedPowerHeatsink(std::optional<double> tjMaxC,
                                           std::optional<double> tAmbC,
                                           std::optional<double> rthJcKPerW,
                                           std::optional<double> rthCsKPerW,
                                           std::optional<double> rthSaKPerW) {
    if (!tjMaxC || !tAmbC || !rthJcKPerW || !rthCsKPerW || !rthSaKPerW) return std::nullopt;
    double rTotal = *rthJcKPerW + *rthCsKPerW + *rthSaKPerW;
    if (rTotal <= 0.0) return std::nullopt;
    double dt = *tjMaxC - *tAmbC;
    if (dt <= 0.0) return 0.0;
    return dt / rTotal;
}

std::optional<double> steadyJunctionTemp(std::optional<double> tRefC,
                                         double powerW,
                                         std::optional<double> rthKPerW) {
    if (!tRefC || !rthKPerW) return std::nullopt;
    if (*rthKPerW < 0.0) return std::nullopt;
    return *tRefC + powerW * (*rthKPerW);
}

DbResolver::~DbResolver() {
    close();
}

bool DbResolver::open(const std::string& coreDbPath) {
    close();
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(coreDbPath.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return false;
    }

    // Spec §4.2: the app checks PRAGMA user_version = 2 on open
    StmtGuard g;
    int userVersion = 0;
    if (sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &g.stmt, nullptr) == SQLITE_OK &&
        sqlite3_step(g.stmt) == SQLITE_ROW) {
        userVersion = sqlite3_column_int(g.stmt, 0);
    }
    if (userVersion != 2) {
        sqlite3_close(db);
        return false;
    }

    sqlite3_exec(db, "PRAGMA foreign_keys = ON;", nullptr, nullptr, nullptr);
    db_ = db;
    return true;
}

void DbResolver::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

std::optional<VariantInfo> DbResolver::findVariantByMpn(const std::string& mpn) const {
    if (!db_ || mpn.empty()) return std::nullopt;
    std::string norm = normalizeMpn(mpn);

    // Exact match on mpn or mpn_norm only (never substring matching).
    const char* sql =
        "SELECT v.variant_id, m.name, v.mpn, v.mpn_norm, COALESCE(v.series,''), p.code, v.lifecycle "
        "FROM variant v "
        "JOIN manufacturer m ON m.manufacturer_id = v.manufacturer_id "
        "LEFT JOIN package p ON p.package_id = v.package_id "
        "WHERE v.mpn = ?1 OR v.mpn_norm = ?2 "
        "ORDER BY CASE WHEN v.mpn = ?1 THEN 0 ELSE 1 END "
        "LIMIT 1";
    StmtGuard g;
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_text(g.stmt, 1, mpn.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(g.stmt, 2, norm.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(g.stmt) != SQLITE_ROW) {
        return std::nullopt;
    }

    VariantInfo info;
    info.variantId = sqlite3_column_int64(g.stmt, 0);
    info.manufacturer = colStr(g.stmt, 1);
    info.mpn = colStr(g.stmt, 2);
    info.mpnNorm = colStr(g.stmt, 3);
    info.series = colStr(g.stmt, 4);
    info.package = colOptStr(g.stmt, 5);
    info.lifecycle = colStr(g.stmt, 6);
    return info;
}

Limit DbResolver::resolve(VariantId variantId,
                          const QuantityId& quantityId,
                          RatingClass ratingClass,
                          const Conditions& conditions) const {
    Limit out;
    if (!db_ || variantId <= 0 || quantityId.empty()) {
        return out;
    }

    std::string rcStr = ratingClassToString(ratingClass);
    std::string sig = canonicalConditionSignature(conditions);

    // 1. Fetch active facts matching exact condition signature
    const char* sql =
        "SELECT f.fact_id, f.status, f.min_value, f.typ_value, f.max_value, "
        "       f.tier, COALESCE(f.document_id, 0), f.page, COALESCE(f.locator,''), "
        "       COALESCE(f.reviewed_by,'') "
        "FROM fact_applies a "
        "JOIN fact f ON f.fact_id = a.fact_id "
        "JOIN condition_set cs ON cs.condition_set_id = f.condition_set_id "
        "WHERE a.variant_id = ?1 "
        "  AND f.quantity_id = ?2 "
        "  AND f.rating_class = ?3 "
        "  AND cs.signature = ?4 "
        "  AND f.superseded_by IS NULL "
        "ORDER BY f.tier DESC, f.fact_id DESC";

    StmtGuard g;
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_int64(g.stmt, 1, variantId);
    sqlite3_bind_text(g.stmt, 2, quantityId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(g.stmt, 3, rcStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(g.stmt, 4, sig.c_str(), -1, SQLITE_TRANSIENT);

    std::vector<Limit> matches;
    while (sqlite3_step(g.stmt) == SQLITE_ROW) {
        Limit l;
        l.factId = sqlite3_column_int64(g.stmt, 0);
        l.lookup = parseStatus(colStr(g.stmt, 1));
        l.min = colOptDbl(g.stmt, 2);
        l.typ = colOptDbl(g.stmt, 3);
        l.max = colOptDbl(g.stmt, 4);
        l.tier = sqlite3_column_int(g.stmt, 5);
        l.documentId = sqlite3_column_int64(g.stmt, 6);
        l.page = colOptInt(g.stmt, 7);
        l.locator = colStr(g.stmt, 8);
        l.reviewedBy = colStr(g.stmt, 9);
        matches.push_back(std::move(l));
    }

    if (matches.empty()) {
        // Check if facts exist for this variant+quantity+rating_class under different conditions
        const char* checkSql =
            "SELECT 1 FROM fact_applies a JOIN fact f ON f.fact_id = a.fact_id "
            "WHERE a.variant_id = ?1 AND f.quantity_id = ?2 AND f.rating_class = ?3 "
            "  AND f.superseded_by IS NULL LIMIT 1";
        StmtGuard cg;
        if (sqlite3_prepare_v2(db_, checkSql, -1, &cg.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int64(cg.stmt, 1, variantId);
            sqlite3_bind_text(cg.stmt, 2, quantityId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(cg.stmt, 3, rcStr.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(cg.stmt) == SQLITE_ROW) {
                out.lookup = Lookup::OutOfRange; // Never extrapolate (Spec §5 Rule 1)
                return out;
            }
        }
        out.lookup = Lookup::NotResearched;
        return out;
    }

    if (matches.size() == 1) {
        return matches.front();
    }

    // Multiple active facts under the exact same condition:
    // If they disagree, report Conflict and use the more restrictive limit (Spec §4.2).
    bool differs = false;
    const Limit& first = matches.front();
    for (size_t i = 1; i < matches.size(); ++i) {
        if (matches[i].lookup != first.lookup ||
            matches[i].min != first.min ||
            matches[i].typ != first.typ ||
            matches[i].max != first.max) {
            differs = true;
            break;
        }
    }

    Limit combined = first;
    if (differs) {
        combined.lookup = Lookup::Conflict;
        combined.conflictCount = static_cast<int>(matches.size());
        // Most restrictive bound: largest min, smallest max
        for (const auto& m : matches) {
            if (m.min.has_value()) {
                combined.min = combined.min.has_value() ? std::max(*combined.min, *m.min) : m.min;
            }
            if (m.max.has_value()) {
                combined.max = combined.max.has_value() ? std::min(*combined.max, *m.max) : m.max;
            }
            combined.tier = std::min(combined.tier, m.tier);
        }
    }
    return combined;
}

std::vector<Limit> DbResolver::getAllFactsForVariant(VariantId variantId) const {
    std::vector<Limit> out;
    if (!db_ || variantId <= 0) return out;
    const char* sql =
        "SELECT f.fact_id, f.status, f.min_value, f.typ_value, f.max_value, "
        "       f.tier, COALESCE(f.document_id, 0), f.page, COALESCE(f.locator,''), "
        "       COALESCE(f.reviewed_by,'') "
        "FROM fact_applies a JOIN fact f ON f.fact_id = a.fact_id "
        "WHERE a.variant_id = ?1 AND f.superseded_by IS NULL "
        "ORDER BY f.fact_id ASC";
    StmtGuard g;
    if (sqlite3_prepare_v2(db_, sql, -1, &g.stmt, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int64(g.stmt, 1, variantId);
    while (sqlite3_step(g.stmt) == SQLITE_ROW) {
        Limit l;
        l.factId = sqlite3_column_int64(g.stmt, 0);
        l.lookup = parseStatus(colStr(g.stmt, 1));
        l.min = colOptDbl(g.stmt, 2);
        l.typ = colOptDbl(g.stmt, 3);
        l.max = colOptDbl(g.stmt, 4);
        l.tier = sqlite3_column_int(g.stmt, 5);
        l.documentId = sqlite3_column_int64(g.stmt, 6);
        l.page = colOptInt(g.stmt, 7);
        l.locator = colStr(g.stmt, 8);
        l.reviewedBy = colStr(g.stmt, 9);
        out.push_back(std::move(l));
    }
    return out;
}

int DbResolver::conflictCount() const {
    if (!db_) return 0;
    StmtGuard g;
    if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM conflict", -1, &g.stmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    if (sqlite3_step(g.stmt) == SQLITE_ROW) {
        return sqlite3_column_int(g.stmt, 0);
    }
    return 0;
}

} // namespace v2
} // namespace bopcore

