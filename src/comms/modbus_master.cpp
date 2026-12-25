#include "modbus_master.h"
#include "pins.h"
#include "core/system_state.h"
#include <Arduino.h>
#include <ModbusClientRTU.h>
#include <math.h>
#include <string.h>

namespace noc {

namespace {

ModbusClientRTU* s_client = nullptr;
NocConfig s_cfgSnapshot{};

volatile bool s_pendingResp = false;
volatile uint32_t s_okCount = 0;
volatile uint32_t s_errCount = 0;
volatile uint32_t s_lastValidRxMs = 0;

// Sequential polling state machine (Gross Flow -> Density -> Temperature)
// Or single contiguous block read if registers are consecutive (0..5)
constexpr uint32_t TOKEN_BLOCK_READ = 0x1001;
constexpr uint32_t TOKEN_FLOW_READ  = 0x1002;
constexpr uint32_t TOKEN_DENS_READ  = 0x1003;
constexpr uint32_t TOKEN_TEMP_READ  = 0x1004;

uint8_t s_step = 0;
float s_tempFlow = 0.0f;
float s_tempDens = 850.0f;
float s_tempTemp = 25.0f;

void onMasterData(ModbusMessage response, uint32_t token) {
    s_pendingResp = false;
    // Standard FC03/FC04 response: byte 0=serverID, byte 1=FC, byte 2=byteCount, bytes 3..N=data
    if (response.size() < 7) {
        s_errCount++;
        return;
    }

    auto readPair = [&](size_t byteOffset) -> float {
        uint16_t w0 = (static_cast<uint16_t>(response[byteOffset]) << 8) | response[byteOffset + 1];
        uint16_t w1 = (static_cast<uint16_t>(response[byteOffset + 2]) << 8) | response[byteOffset + 3];
        return ModbusMasterManager::decodeFloat(w0, w1, s_cfgSnapshot.floatOrder);
    };

    const uint32_t nowMs = millis();

    if (token == TOKEN_BLOCK_READ && response.size() >= 15) {
        const uint16_t base = s_cfgSnapshot.regGrossFlow;
        const size_t offFlow = 3;
        const size_t offDens = 3 + static_cast<size_t>(s_cfgSnapshot.regDensity - base) * 2;
        const size_t offTemp = 3 + static_cast<size_t>(s_cfgSnapshot.regTemperature - base) * 2;
        if (offTemp + 4 <= response.size()) {
            s_tempFlow = readPair(offFlow);
            s_tempDens = readPair(offDens);
            s_tempTemp = readPair(offTemp);
            s_okCount++;
            s_lastValidRxMs = nowMs;
            g_state.updateMeterInputs(s_tempFlow, s_tempDens, s_tempTemp, true,
                                      nowMs, s_okCount, s_errCount);
        } else {
            s_errCount++;
        }
        return;
    }

    if (token == TOKEN_FLOW_READ) {
        s_tempFlow = readPair(3);
    } else if (token == TOKEN_DENS_READ) {
        s_tempDens = readPair(3);
    } else if (token == TOKEN_TEMP_READ) {
        s_tempTemp = readPair(3);
        s_okCount++;
        s_lastValidRxMs = nowMs;
        g_state.updateMeterInputs(s_tempFlow, s_tempDens, s_tempTemp, true,
                                  nowMs, s_okCount, s_errCount);
    }
}

void onMasterError(Error error, uint32_t token) {
    (void)error;
    (void)token;
    s_pendingResp = false;
    s_errCount++;
}

} // namespace

float ModbusMasterManager::decodeFloat(uint16_t w0, uint16_t w1, FloatByteOrder order) {
    uint8_t b[4]{};
    const uint8_t a = (w0 >> 8) & 0xFF;
    const uint8_t c = w0 & 0xFF;
    const uint8_t d = (w1 >> 8) & 0xFF;
    const uint8_t e = w1 & 0xFF;

    switch (order) {
        case FloatByteOrder::ABCD:
            b[3] = a; b[2] = c; b[1] = d; b[0] = e;
            break;
        case FloatByteOrder::CDAB:
            b[3] = d; b[2] = e; b[1] = a; b[0] = c;
            break;
        case FloatByteOrder::BADC:
            b[3] = c; b[2] = a; b[1] = e; b[0] = d;
            break;
        case FloatByteOrder::DCBA:
            b[3] = e; b[2] = d; b[1] = c; b[0] = a;
            break;
    }
    float out = 0.0f;
    memcpy(&out, b, sizeof(float));
    return isfinite(out) ? out : 0.0f;
}

void ModbusMasterManager::init(const NocConfig& cfg) {
    s_cfgSnapshot = cfg;
    activeBaud_ = cfg.masterBaud;

    RTUutils::prepareHardwareSerial(Serial1);
    Serial1.begin(cfg.masterBaud, SERIAL_8N1, PIN_RS485_M_RX, PIN_RS485_M_TX);

    if (s_client == nullptr) {
        s_client = new ModbusClientRTU(PIN_RS485_M_DE, 16);
        s_client->onDataHandler(&onMasterData);
        s_client->onErrorHandler(&onMasterError);
        s_client->setTimeout(cfg.commTimeoutMs > 500 ? cfg.commTimeoutMs : 1000);
        s_client->begin(Serial1, 0);
    }
    initialized_ = true;
}

void ModbusMasterManager::reconfigure(const NocConfig& cfg) {
    s_cfgSnapshot = cfg;
    if (cfg.masterBaud != activeBaud_) {
        activeBaud_ = cfg.masterBaud;
        Serial1.updateBaudRate(activeBaud_);
    }
    if (s_client) {
        s_client->setTimeout(cfg.commTimeoutMs > 500 ? cfg.commTimeoutMs : 1000);
    }
}

void ModbusMasterManager::loop(const NocConfig& cfg, uint32_t nowMs) {
    s_cfgSnapshot = cfg;

    // Bench Simulator Mode: feed configured 3-parameter simulator directly
    if (cfg.inputMode == InputSourceMode::BENCH_SIMULATOR) {
        if ((nowMs - lastPollMs_) >= 200) {
            lastPollMs_ = nowMs;
            g_state.updateMeterInputs(cfg.simGrossFlowM3h,
                                      cfg.simDensityKgM3,
                                      cfg.simTempC,
                                      true,
                                      nowMs,
                                      s_okCount,
                                      s_errCount);
        }
        return;
    }

    if (!initialized_ || !s_client) return;

    // Check comm-loss timeout
    if (s_lastValidRxMs > 0 && (nowMs - s_lastValidRxMs) > cfg.commTimeoutMs) {
        g_state.updateMeterInputs(0.0f, 0.0f, 0.0f, false,
                                  s_lastValidRxMs, s_okCount, s_errCount);
    } else if (s_lastValidRxMs == 0 && nowMs > cfg.commTimeoutMs) {
        g_state.updateMeterInputs(0.0f, 0.0f, 0.0f, false,
                                  0, s_okCount, s_errCount);
    }

    if (s_pendingResp) {
        return;
    }

    const uint16_t interval = (cfg.pollIntervalMs >= 100) ? cfg.pollIntervalMs : 500;
    if ((nowMs - lastPollMs_) < interval) {
        return;
    }
    lastPollMs_ = nowMs;

    const uint8_t fc = cfg.masterUseInputRegs ? READ_INPUT_REGISTER : READ_HOLD_REGISTER;

    // Fast path: if flow/density/temp sit in a compact <= 12-register window, read in 1 frame
    const uint16_t minReg = cfg.regGrossFlow;
    if (cfg.regDensity >= minReg && cfg.regTemperature >= minReg &&
        (cfg.regTemperature - minReg) <= 10 && (cfg.regDensity - minReg) <= 10) {
        const uint16_t maxEnd = (cfg.regDensity > cfg.regTemperature ? cfg.regDensity : cfg.regTemperature) + 2;
        const uint16_t count = maxEnd - minReg;
        s_pendingResp = true;
        Error err = s_client->addRequest(TOKEN_BLOCK_READ, cfg.meterSlaveId, fc, minReg, count);
        if (err != SUCCESS) {
            s_pendingResp = false;
            s_errCount++;
        }
        return;
    }

    // Separate register addresses: poll 3 variables sequentially
    uint16_t targetReg = cfg.regGrossFlow;
    uint32_t tok = TOKEN_FLOW_READ;
    if (s_step == 1) {
        targetReg = cfg.regDensity;
        tok = TOKEN_DENS_READ;
    } else if (s_step == 2) {
        targetReg = cfg.regTemperature;
        tok = TOKEN_TEMP_READ;
    }
    s_step = (s_step + 1) % 3;

    s_pendingResp = true;
    Error err = s_client->addRequest(tok, cfg.meterSlaveId, fc, targetReg, 2);
    if (err != SUCCESS) {
        s_pendingResp = false;
        s_errCount++;
    }
}

} // namespace noc
