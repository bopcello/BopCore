#pragma once
#include "catalog.h"
#include <cstdint>
#include <string>
#include <vector>

namespace bopcore {

enum PinCapability : uint32_t {
    PIN_CAP_NONE    = 0,
    PIN_CAP_GPIO_IN = 1u << 0,
    PIN_CAP_GPIO_OUT= 1u << 1,
    PIN_CAP_ADC     = 1u << 2,
    PIN_CAP_DAC     = 1u << 3,
    PIN_CAP_PWM     = 1u << 4,
    PIN_CAP_UART    = 1u << 5,
    PIN_CAP_SPI     = 1u << 6,
    PIN_CAP_I2C     = 1u << 7,
    PIN_CAP_EXT_INT = 1u << 8,
    PIN_CAP_CAN     = 1u << 9,
    PIN_CAP_USB     = 1u << 10,
    PIN_CAP_POWER   = 1u << 11,
    PIN_CAP_GND     = 1u << 12,
    PIN_CAP_RESET   = 1u << 13,
    PIN_CAP_CLOCK   = 1u << 14,
};

struct PinSpec {
    int physicalPin = 0;         // 1-based package pin number
    std::string name;            // e.g. "P0.16", "PA5", "GP16", "P1.0"
    std::string aliases;         // e.g. "D13,SCK" or "AD0.1,EINT0"
    int gpioIndex = -1;          // Unified GPIO index (0..63) or -1 if non-GPIO
    uint32_t capabilities = PIN_CAP_NONE;

    int adcChannel = -1;         // -1 if no ADC on this pin
    int adcBits = 0;             // e.g. 10, 12, 14, 16
    uint32_t adcMaxSampleRateHz = 0; // e.g. 400000 for 400 kSPS
    int dacChannel = -1;         // -1 if no DAC
    int dacBits = 0;
    int maxDriveMa = 4;          // sink/source drive current rating
    bool is5VTolerant = false;

    uint32_t regDirAddr = 0;     // Direction register address
    uint32_t regOutAddr = 0;     // Output / SET register address
    uint32_t regInAddr = 0;      // Input / PIN register address
    uint32_t regBitMask = 0;     // Bit mask within port register

    std::vector<std::string> altFunctions;

    bool hasCap(PinCapability c) const { return (capabilities & static_cast<uint32_t>(c)) != 0; }
    std::string capSummary() const;
};

struct McuDatasheet {
    std::string mcuId;
    std::string name;
    std::string vendor;
    std::string packageName;     // e.g. "LQFP64", "DIP28", "QFN56"
    uint32_t nominalClockHz = 16000000;
    uint32_t maxClockHz = 16000000;
    int vccMinMv = 2700;
    int vccMaxMv = 3600;
    int vrefMv = 3300;
    int vilMaxMv = 800;          // Logic LOW input threshold
    int vihMinMv = 2000;         // Logic HIGH input threshold
    int adcResolutionBits = 10;
    uint32_t adcMaxSampleRateHz = 200000;
    int dacResolutionBits = 0;
    std::string sourceAttribution; // e.g. "Built-in + CMSIS-SVD / modm-devices"
    std::string localPackFile;     // path to cached pinout.json or imported datasheet
    std::vector<PinSpec> pins;

    const PinSpec* findPinByName(const std::string& token) const;
    const PinSpec* findPinByGpioIndex(int gpioIdx) const;
    const PinSpec* findPinByPhysical(int physPin) const;
    std::vector<const PinSpec*> gpioPins() const;
};

struct DatasheetSourceLink {
    std::string label;
    std::string format; // "svd", "modm-xml", "stm32-json", "atdf", "csv"
    std::string url;
};

class McuPinDatabase {
public:
    // Returns full pinout & electrical datasheet for any MCU in catalog (loads cached user import if present).
    static McuDatasheet getDatasheet(const std::string& mcuId);

    // Parses & persists a user-supplied or downloaded datasheet file (.json, .svd, .xml modm, .atdf, .csv).
    static bool importFromFile(const std::string& mcuId, const std::string& filePath, std::string& outMessage);
    static bool importFromContent(const std::string& mcuId, const std::string& content,
                                  const std::string& formatHint, const std::string& attribution,
                                  std::string& outMessage);

    // Downloads any user-specified datasheet URL (or curated open-source pack) and imports it.
    static bool downloadDatasheetUrl(const std::string& mcuId, const std::string& url, std::string& outMessage);

    // Returns curated open-source datasheet URLs (cmsis-svd-data, modm-devices, stm32-data) for an MCU.
    static std::vector<DatasheetSourceLink> suggestOpenSourceUrls(const std::string& mcuId);

    // Serializes / parses BopCore canonical pinout.json format.
    static std::string toJson(const McuDatasheet& ds);
    static bool fromJson(const std::string& json, McuDatasheet& outDs);
    static std::string formatHumanReport(const McuDatasheet& ds);
};

} // namespace bopcore

