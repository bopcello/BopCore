#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

namespace bopcore {
namespace v2 {

using VariantId = std::int64_t;
using QuantityId = std::string;

enum class RatingClass {
    AbsMax,
    Recommended,
    Electrical,
    Switching,
    Thermal,
    Mechanical
};

enum class Lookup {
    Found,
    NotPublished,
    NotApplicable,
    NotResearched,
    Withheld,
    OutOfRange,
    Conflict
};

enum class Verdict {
    Ok,
    Violated,
    NotChecked
};

struct ConditionValue {
    std::optional<double> num;
    std::optional<std::string> text;
};

using Conditions = std::map<std::string, ConditionValue>;

struct Limit {
    Lookup lookup = Lookup::NotResearched;
    std::optional<double> min;    // no numeric defaults anywhere (Spec §5)
    std::optional<double> typ;
    std::optional<double> max;
    int tier = 0;
    std::int64_t factId = 0;      // lets the UI open the evidence
    std::int64_t documentId = 0;
    std::optional<int> page;
    std::string locator;
    std::string reviewedBy;
    int conflictCount = 0;
};

struct VariantInfo {
    VariantId variantId = 0;
    std::string manufacturer;
    std::string mpn;
    std::string mpnNorm;
    std::string series;
    std::optional<std::string> package;
    std::string lifecycle;
};

struct CircuitCheckSummary {
    int passed = 0;
    int failed = 0;
    int notChecked = 0;

    std::string format() const;
};

// Pure helpers (no DB needed)
std::string normalizeMpn(const std::string& mpn);
std::string canonicalConditionSignature(const Conditions& conditions);
const char* ratingClassToString(RatingClass rc);
const char* lookupToString(Lookup l);
const char* verdictToString(Verdict v);

// Spec §5 Rule 3:
// - Returns NotChecked unless lookup is Found or Conflict.
// - A tier 0 or 1 limit may produce Violated, never Ok.
Verdict check(double simulated, const Limit& limit);

// Spec §6.1 Steady-state allowed power (returns std::nullopt if inputs missing/invalid)
std::optional<double> allowedPowerFreeAir(std::optional<double> tjMaxC,
                                          std::optional<double> tAmbC,
                                          std::optional<double> rthJaKPerW);

std::optional<double> allowedPowerHeatsink(std::optional<double> tjMaxC,
                                           std::optional<double> tAmbC,
                                           std::optional<double> rthJcKPerW,
                                           std::optional<double> rthCsKPerW,
                                           std::optional<double> rthSaKPerW);

std::optional<double> steadyJunctionTemp(std::optional<double> tRefC,
                                         double powerW,
                                         std::optional<double> rthKPerW);

// Spec §5: Single owner for reading limits from v2 core.sqlite
class DbResolver {
public:
    DbResolver() = default;
    ~DbResolver();

    DbResolver(const DbResolver&) = delete;
    DbResolver& operator=(const DbResolver&) = delete;

    // Opens a v2 core.sqlite database; rejects files whose PRAGMA user_version != 2.
    bool open(const std::string& coreDbPath);
    void close();
    bool isOpen() const { return db_ != nullptr; }

    // Exact orderable MPN lookup (never substring matching, Spec §3 #1 & §8 #4).
    std::optional<VariantInfo> findVariantByMpn(const std::string& mpn) const;

    // Spec §5 resolver: exact condition matching; never extrapolates.
    Limit resolve(VariantId variantId,
                  const QuantityId& quantityId,
                  RatingClass ratingClass,
                  const Conditions& conditions = {}) const;

    // Returns all active facts for one variant (for UI / evidence panel).
    std::vector<Limit> getAllFactsForVariant(VariantId variantId) const;

    // Active conflict count derived from v2 `conflict` view.
    int conflictCount() const;

private:
    sqlite3* db_ = nullptr;
};

} // namespace v2
} // namespace bopcore

