#pragma once

#include "noc_types.h"
#include <Adafruit_FRAM_I2C.h>

namespace noc {

// Manages MB85RC64TA / MB85RC256V I2C FRAM:
// - Dual-bank A/B atomic totalizers (0x0000 & 0x0100) with CRC32
// - Configuration backup & restoration slot (0x0400) with CRC32 (#28)
class FramStorage {
public:
    static constexpr uint32_t TOT_MAGIC       = 0x4E544F54; // "NTOT"
    static constexpr uint32_t CFG_BKUP_MAGIC  = 0x4E43424B; // "NCBK"
    static constexpr uint16_t ADDR_BANK_A     = 0x0000;
    static constexpr uint16_t ADDR_BANK_B     = 0x0100;
    static constexpr uint16_t ADDR_CFG_BACKUP = 0x0400;

    bool init();
    bool isOk() const { return ok_; }
    bool hasConfigBackup() const { return cfgBackupOk_; }

    bool loadTotalizers(TotalizerData& tot);
    bool saveTotalizers(TotalizerData& tot);

    bool backupConfig(const NocConfig& cfg);
    bool restoreConfig(NocConfig& cfg);

private:
    struct ConfigBackupBlob {
        uint32_t magic;
        NocConfig cfg;
        uint32_t crc32;
    };

    Adafruit_FRAM_I2C fram_;
    bool ok_ = false;
    bool cfgBackupOk_ = false;
    bool nextBankB_ = false;

    static uint32_t calcBytesCrc32(const uint8_t* data, size_t len);
    bool readBank(uint16_t baseAddr, TotalizerData& out);
    bool writeBank(uint16_t baseAddr, const TotalizerData& in);
};

} // namespace noc
