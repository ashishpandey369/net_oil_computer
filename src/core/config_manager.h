#pragma once

#include "noc_types.h"

namespace noc {

class ConfigManager {
public:
    static constexpr uint32_t CONFIG_MAGIC = 0x4E4F4332; // "NOC2"
    static constexpr uint16_t CONFIG_VERSION = 2;

    static void loadDefaults(NocConfig& cfg);
    static bool load(NocConfig& cfg);
    static bool save(const NocConfig& cfg);
    static void factoryReset(NocConfig& cfg);
};

} // namespace noc
