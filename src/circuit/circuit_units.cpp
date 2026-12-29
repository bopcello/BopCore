#include "circuit_units.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace bopcore {

namespace {

std::string trimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string toLowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

double suffixMultiplier(char c, bool allowFemto) {
    switch (c) {
        case 't': case 'T': return 1e12;
        case 'g': case 'G': return 1e9;
        case 'M': return 1e6;
        case 'k': case 'K': return 1e3;
        case 'r': case 'R': return 1.0;
        case 'm': return 1e-3;
        case 'u': case 'U': return 1e-6;
        case 'n': case 'N': return 1e-9;
        case 'p': case 'P': return 1e-12;
        case 'f': return allowFemto ? 1e-15 : 0.0;
        default: return 0.0;
    }
}

bool endsWithIgnoreCase(const std::string& s, const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    return toLowerCopy(s.substr(s.size() - suffix.size())) == toLowerCopy(suffix);
}

} // namespace

bool parseEngineeringValue(const std::string& input, double& outValue, bool requirePositive) {
    std::string s = trimCopy(input);
    if (s.empty()) return false;

    // Normalize UTF-8 micro sign (µ = C2 B5, μ = CE BC) to 'u'
    for (size_t i = 0; i + 1 < s.size();) {
        unsigned char c0 = static_cast<unsigned char>(s[i]);
        unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
        if ((c0 == 0xC2 && c1 == 0xB5) || (c0 == 0xCE && c1 == 0xBC)) {
            s.replace(i, 2, "u");
        } else {
            ++i;
        }
    }

    // Remove internal spaces (e.g., "10 uF" -> "10uF")
    s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return std::isspace(c) != 0; }), s.end());
    if (s.empty()) return false;

    // Strip common trailing unit words (case-insensitive)
    for (const char* unitWord : {"ohms", "ohm", "farads", "farad", "henries", "henry", "seconds", "second", "secs", "sec", "hz"}) {
        if (endsWithIgnoreCase(s, unitWord) && s.size() > std::char_traits<char>::length(unitWord)) {
            s.resize(s.size() - std::char_traits<char>::length(unitWord));
            break;
        }
    }
    // Strip UTF-8 Ohm symbol Ω (CE A9) or Ω (E2 84 A6)
    if (s.size() >= 2 && static_cast<unsigned char>(s[s.size() - 2]) == 0xCE &&
        static_cast<unsigned char>(s[s.size() - 1]) == 0xA9) {
        s.resize(s.size() - 2);
    } else if (s.size() >= 3 && static_cast<unsigned char>(s[s.size() - 3]) == 0xE2 &&
               static_cast<unsigned char>(s[s.size() - 2]) == 0x84 &&
               static_cast<unsigned char>(s[s.size() - 1]) == 0xA6) {
        s.resize(s.size() - 3);
    }

    // Strip trailing single-letter unit 'F', 'H', 'V', 'A' when preceded by a digit or SI prefix
    if (s.size() >= 2) {
        char last = s.back();
        char prev = s[s.size() - 2];
        bool prevIsNumOrPrefix = std::isdigit(static_cast<unsigned char>(prev)) ||
                                 prev == '.' || suffixMultiplier(prev, true) > 0.0;
        if (prevIsNumOrPrefix && (last == 'F' || last == 'H' || last == 'h' || last == 'V' || last == 'v' || last == 'A' || last == 'a' || last == 'S' || last == 's')) {
            s.pop_back();
        }
    }
    if (s.empty()) return false;

    // Check for "meg" / "MEG" suffix
    double mult = 1.0;
    if (endsWithIgnoreCase(s, "meg")) {
        mult = 1e6;
        s.resize(s.size() - 3);
    } else {
        // Check for European infix notation like "4k7", "2u2", "4R7", "10n5"
        // (only if there's no 'e'/'E' scientific exponent)
        bool hasSciExp = false;
        for (size_t i = 1; i + 1 < s.size(); ++i) {
            if ((s[i] == 'e' || s[i] == 'E') &&
                (std::isdigit(static_cast<unsigned char>(s[i + 1])) || s[i + 1] == '+' || s[i + 1] == '-')) {
                hasSciExp = true;
                break;
            }
        }
        if (!hasSciExp) {
            size_t infixPos = std::string::npos;
            double infixMult = 0.0;
            for (size_t i = 1; i + 1 < s.size(); ++i) {
                double m = suffixMultiplier(s[i], true);
                if (m > 0.0 && std::isdigit(static_cast<unsigned char>(s[i - 1])) &&
                    std::isdigit(static_cast<unsigned char>(s[i + 1]))) {
                    infixPos = i;
                    infixMult = m;
                    break;
                }
            }
            if (infixPos != std::string::npos) {
                s[infixPos] = '.';
                mult = infixMult;
            } else if (!s.empty()) {
                double m = suffixMultiplier(s.back(), true);
                if (m > 0.0) {
                    mult = m;
                    s.pop_back();
                }
            }
        }
    }

    if (s.empty()) return false;
    char* endPtr = nullptr;
    double base = std::strtod(s.c_str(), &endPtr);
    if (endPtr == s.c_str() || *endPtr != '\0') return false;

    double val = base * mult;
    if (!std::isfinite(val)) return false;
    if (requirePositive && val <= 0.0) return false;

    outValue = val;
    return true;
}

std::string formatEngineeringInput(double value) {
    if (!std::isfinite(value) || value == 0.0) return "0";
    double absV = std::abs(value);
    struct Prefix { double scale; const char* sym; };
    static constexpr Prefix prefixes[] = {
        {1e12, "T"},
        {1e9,  "G"},
        {1e6,  "M"},
        {1e3,  "k"},
        {1.0,  ""},
        {1e-3, "m"},
        {1e-6, "u"},
        {1e-9, "n"},
        {1e-12,"p"},
        {1e-15,"f"},
    };
    double chosenScale = 1.0;
    const char* chosenSym = "";
    for (const auto& p : prefixes) {
        if (absV >= p.scale * 0.999999) {
            chosenScale = p.scale;
            chosenSym = p.sym;
            break;
        }
    }
    if (absV < 1e-15) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.6g", value);
        return buf;
    }
    double scaled = value / chosenScale;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6g", scaled);
    return std::string(buf) + chosenSym;
}

std::string formatEngineeringValue(double value, const char* unit) {
    std::string base = formatEngineeringInput(value);
    if (unit && unit[0] != '\0') {
        return base + " " + unit;
    }
    return base;
}

} // namespace bopcore

