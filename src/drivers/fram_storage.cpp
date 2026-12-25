#include "fram_storage.h"
#include "i2c_bus.h"
#include "pins.h"
#include "core/config_manager.h"
#include <string.h>

namespace noc {

uint32_t FramStorage::calcBytesCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

bool FramStorage::init() {
    if (!I2cBus::lock(100)) return false;
    if (I2cBus::isMuxPresent()) {
        I2cBus::disableMux();
    }
    ok_ = fram_.begin(I2C_ADDR_FRAM, &Wire);
    I2cBus::unlock();

    if (ok_) {
        NocConfig dummy{};
        cfgBackupOk_ = restoreConfig(dummy);
    }
    return ok_;
}

bool FramStorage::readBank(uint16_t baseAddr, TotalizerData& out) {
    if (!ok_) return false;
    uint8_t* buf = reinterpret_cast<uint8_t*>(&out);
    if (!I2cBus::lock(100)) return false;
    bool res = fram_.read(baseAddr, buf, sizeof(TotalizerData));
    I2cBus::unlock();
    if (!res) return false;

    if (out.magic != TOT_MAGIC) return false;
    return out.crc32 == calcBytesCrc32(buf, sizeof(TotalizerData) - sizeof(uint32_t));
}

bool FramStorage::writeBank(uint16_t baseAddr, const TotalizerData& in) {
    if (!ok_) return false;
    TotalizerData tmp = in;
    uint8_t* buf = reinterpret_cast<uint8_t*>(&tmp);
    if (!I2cBus::lock(100)) return false;
    bool res = fram_.write(baseAddr, buf, sizeof(TotalizerData));
    I2cBus::unlock();
    return res;
}

bool FramStorage::loadTotalizers(TotalizerData& tot) {
    TotalizerData a{}, b{};
    const bool validA = readBank(ADDR_BANK_A, a);
    const bool validB = readBank(ADDR_BANK_B, b);

    if (validA && validB) {
        if (b.sequence >= a.sequence) {
            tot = b;
            nextBankB_ = false;
        } else {
            tot = a;
            nextBankB_ = true;
        }
        return true;
    }
    if (validA) {
        tot = a;
        nextBankB_ = true;
        return true;
    }
    if (validB) {
        tot = b;
        nextBankB_ = false;
        return true;
    }

    memset(&tot, 0, sizeof(tot));
    tot.magic = TOT_MAGIC;
    tot.sequence = 1;
    tot.crc32 = calcBytesCrc32(reinterpret_cast<const uint8_t*>(&tot),
                               sizeof(TotalizerData) - sizeof(uint32_t));
    nextBankB_ = false;
    return false;
}

bool FramStorage::saveTotalizers(TotalizerData& tot) {
    if (!ok_) return false;
    tot.magic = TOT_MAGIC;
    tot.sequence++;
    tot.crc32 = calcBytesCrc32(reinterpret_cast<const uint8_t*>(&tot),
                               sizeof(TotalizerData) - sizeof(uint32_t));

    const uint16_t targetAddr = nextBankB_ ? ADDR_BANK_B : ADDR_BANK_A;
    bool written = writeBank(targetAddr, tot);
    if (written) {
        nextBankB_ = !nextBankB_;
    }
    return written;
}

bool FramStorage::backupConfig(const NocConfig& cfg) {
    if (!ok_) return false;
    ConfigBackupBlob blob{};
    blob.magic = CFG_BKUP_MAGIC;
    blob.cfg   = cfg;
    blob.crc32 = calcBytesCrc32(reinterpret_cast<const uint8_t*>(&blob),
                                sizeof(ConfigBackupBlob) - sizeof(uint32_t));
    if (!I2cBus::lock(100)) return false;
    bool res = fram_.write(ADDR_CFG_BACKUP, reinterpret_cast<uint8_t*>(&blob), sizeof(ConfigBackupBlob));
    I2cBus::unlock();
    if (res) {
        cfgBackupOk_ = true;
    }
    return res;
}

bool FramStorage::restoreConfig(NocConfig& cfg) {
    if (!ok_) return false;
    ConfigBackupBlob blob{};
    if (!I2cBus::lock(100)) return false;
    bool res = fram_.read(ADDR_CFG_BACKUP, reinterpret_cast<uint8_t*>(&blob), sizeof(ConfigBackupBlob));
    I2cBus::unlock();
    if (!res) return false;

    if (blob.magic != CFG_BKUP_MAGIC) return false;
    const uint32_t expected = calcBytesCrc32(reinterpret_cast<const uint8_t*>(&blob),
                                             sizeof(ConfigBackupBlob) - sizeof(uint32_t));
    if (blob.crc32 != expected ||
        blob.cfg.magic != ConfigManager::CONFIG_MAGIC ||
        blob.cfg.version != ConfigManager::CONFIG_VERSION) {
        return false;
    }

    cfg = blob.cfg;
    cfgBackupOk_ = true;
    return true;
}

} // namespace noc
