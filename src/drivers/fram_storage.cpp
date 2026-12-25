#include "fram_storage.h"
#include "i2c_bus.h"
#include "pins.h"
#include <string.h>

namespace noc {

uint32_t FramStorage::calcCrc32(const TotalizerData& tot) {
    const uint8_t* data = reinterpret_cast<const uint8_t*>(&tot);
    const size_t len = sizeof(TotalizerData) - sizeof(uint32_t); // Exclude trailing crc32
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
    // Disable mux channels before talking to main-bus FRAM (0x50)
    if (I2cBus::isMuxPresent()) {
        I2cBus::disableMux();
    }
    ok_ = fram_.begin(I2C_ADDR_FRAM, &Wire);
    I2cBus::unlock();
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
    return out.crc32 == calcCrc32(out);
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

    // Fresh FRAM or uninitialized banks -> zero out and initialize
    memset(&tot, 0, sizeof(tot));
    tot.magic = TOT_MAGIC;
    tot.sequence = 1;
    tot.crc32 = calcCrc32(tot);
    nextBankB_ = false;
    return false;
}

bool FramStorage::saveTotalizers(TotalizerData& tot) {
    if (!ok_) return false;
    tot.magic = TOT_MAGIC;
    tot.sequence++;
    tot.crc32 = calcCrc32(tot);

    const uint16_t targetAddr = nextBankB_ ? ADDR_BANK_B : ADDR_BANK_A;
    bool written = writeBank(targetAddr, tot);
    if (written) {
        nextBankB_ = !nextBankB_;
    }
    return written;
}

} // namespace noc
