#pragma once

#include "noc_types.h"
#include "modbus_map.h"

namespace noc {

// RS-485 Port 2: Galvanically isolated Modbus RTU Slave exposing read-only shadow
// registers (FC03 Holding & FC04 Input) for SCADA, DCS, and PC USB-RS485 telemetry.
class ModbusSlaveManager {
public:
    void init(const NocConfig& cfg);
    void reconfigure(const NocConfig& cfg);

    // Refreshes the shadow register bank from live process & totalizer snapshots
    void syncShadowRegisters(const NocConfig& cfg,
                             const ProcessData& proc,
                             const TotalizerData& tot);

private:
    uint8_t activeSlaveId_ = 10;
    uint32_t activeBaud_ = 19200;
};

} // namespace noc
