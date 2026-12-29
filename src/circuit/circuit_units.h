#pragma once
#include <string>

namespace bopcore {

// Parses an engineering/SPICE numeric string (e.g., "4.7k", "4k7", "100uF", "10mH", "1M", "2.2e-6")
// Returns true if valid; sets outValue. If requirePositive is true, rejects <= 0.
bool parseEngineeringValue(const std::string& input, double& outValue, bool requirePositive = true);

// Formats a value with SI prefix for display (e.g., 4700 -> "4.7k Ohm", 1e-4 -> "100u F")
std::string formatEngineeringValue(double value, const char* unit = "");

// Formats a value with SI prefix for an editable text box without unit (e.g., 4700 -> "4.7k", 1e-4 -> "100u")
std::string formatEngineeringInput(double value);

} // namespace bopcore

