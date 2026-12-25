#pragma once

#include "noc_types.h"

namespace noc {

// RS-485 Port 1: Modbus RTU Master polling Coriolis flowmeter (or simulator).
class ModbusMasterManager {
public:
    void init(const NocConfig& cfg);
    void reconfigure(const NocConfig& cfg);

    // Non-blocking periodic poll call (runs in CommTask on Core 0)
    void loop(const NocConfig& cfg, uint32_t nowMs);

    static float decodeFloat(uint16_t w0, uint16_t w1, FloatByteOrder order);

private:
    uint32_t lastPollMs_ = 0;
    uint32_t activeBaud_ = 9600;
    bool initialized_ = false;
};

} // namespace noc
