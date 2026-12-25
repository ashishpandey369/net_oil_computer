#pragma once

#include "noc_types.h"
#include <Adafruit_FRAM_I2C.h>

namespace noc {

// Manages MB85RC64TA / MB85RC256V I2C FRAM with dual-bank A/B atomic totalizers.
// Even if power fails mid-write, the alternate valid CRC32 bank is recovered cleanly.
class FramStorage {
public:
    static constexpr uint32_t TOT_MAGIC   = 0x4E544F54; // "NTOT"
    static constexpr uint16_t ADDR_BANK_A = 0x0000;
    static constexpr uint16_t ADDR_BANK_B = 0x0100;

    bool init();
    bool isOk() const { return ok_; }

    bool loadTotalizers(TotalizerData& tot);
    bool saveTotalizers(TotalizerData& tot);

private:
    Adafruit_FRAM_I2C fram_;
    bool ok_ = false;
    bool nextBankB_ = false;

    static uint32_t calcCrc32(const TotalizerData& tot);
    bool readBank(uint16_t baseAddr, TotalizerData& out);
    bool writeBank(uint16_t baseAddr, const TotalizerData& in);
};

} // namespace noc
