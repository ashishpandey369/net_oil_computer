#include "modbus_slave.h"
#include "pins.h"
#include <Arduino.h>
#include <ModbusServerRTU.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>

namespace noc {

namespace {

ModbusServerRTU* s_server = nullptr;
uint16_t s_shadowRegs[ModbusSlaveMap::TOTAL_REG_COUNT]{};
SemaphoreHandle_t s_regMutex = nullptr;

void writeFloatToRegs(uint16_t startReg, float val) {
    if (startReg + 1 >= ModbusSlaveMap::TOTAL_REG_COUNT) return;
    uint8_t b[4]{};
    memcpy(b, &val, sizeof(float));
    // Standard big-endian IEEE-754 ABCD
    s_shadowRegs[startReg]     = (static_cast<uint16_t>(b[3]) << 8) | b[2];
    s_shadowRegs[startReg + 1] = (static_cast<uint16_t>(b[1]) << 8) | b[0];
}

void writeU32ToRegs(uint16_t startReg, uint32_t val) {
    if (startReg + 1 >= ModbusSlaveMap::TOTAL_REG_COUNT) return;
    s_shadowRegs[startReg]     = static_cast<uint16_t>((val >> 16) & 0xFFFFu);
    s_shadowRegs[startReg + 1] = static_cast<uint16_t>(val & 0xFFFFu);
}

ModbusMessage readShadowWorker(ModbusMessage request) {
    ModbusMessage response;
    uint16_t addr = 0;
    uint16_t words = 0;
    request.get(2, addr);
    request.get(4, words);

    if (words == 0 || words > 125 || (addr + words) > ModbusSlaveMap::TOTAL_REG_COUNT) {
        response.setError(request.getServerID(), request.getFunctionCode(), ILLEGAL_DATA_ADDRESS);
        return response;
    }

    response.add(request.getServerID(), request.getFunctionCode(), static_cast<uint8_t>(words * 2));

    if (s_regMutex && xSemaphoreTake(s_regMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        for (uint16_t i = 0; i < words; ++i) {
            response.add(s_shadowRegs[addr + i]);
        }
        xSemaphoreGive(s_regMutex);
    } else {
        for (uint16_t i = 0; i < words; ++i) {
            response.add(static_cast<uint16_t>(0));
        }
    }

    return response;
}

} // namespace

void ModbusSlaveManager::init(const NocConfig& cfg) {
    if (s_regMutex == nullptr) {
        s_regMutex = xSemaphoreCreateMutex();
    }
    memset(s_shadowRegs, 0, sizeof(s_shadowRegs));

    activeSlaveId_ = cfg.slaveId;
    activeBaud_ = cfg.slaveBaud;

    RTUutils::prepareHardwareSerial(Serial2);
    Serial2.begin(cfg.slaveBaud, SERIAL_8N1, PIN_RS485_S_RX, PIN_RS485_S_TX);

    if (s_server == nullptr) {
        s_server = new ModbusServerRTU(2000, PIN_RS485_S_DE);
        s_server->registerWorker(activeSlaveId_, READ_HOLD_REGISTER, &readShadowWorker);
        s_server->registerWorker(activeSlaveId_, READ_INPUT_REGISTER, &readShadowWorker);
        s_server->begin(Serial2, 0);
    }
}

void ModbusSlaveManager::reconfigure(const NocConfig& cfg) {
    if (cfg.slaveBaud != activeBaud_) {
        activeBaud_ = cfg.slaveBaud;
        Serial2.updateBaudRate(activeBaud_);
    }
    if (s_server && cfg.slaveId != activeSlaveId_) {
        s_server->unregisterWorker(activeSlaveId_, READ_HOLD_REGISTER);
        s_server->unregisterWorker(activeSlaveId_, READ_INPUT_REGISTER);
        activeSlaveId_ = cfg.slaveId;
        s_server->registerWorker(activeSlaveId_, READ_HOLD_REGISTER, &readShadowWorker);
        s_server->registerWorker(activeSlaveId_, READ_INPUT_REGISTER, &readShadowWorker);
    }
}

void ModbusSlaveManager::syncShadowRegisters(const NocConfig& cfg,
                                             const ProcessData& proc,
                                             const TotalizerData& tot) {
    if (!s_regMutex || xSemaphoreTake(s_regMutex, pdMS_TO_TICKS(15)) != pdTRUE) {
        return;
    }

    writeFloatToRegs(ModbusSlaveMap::REG_GROSS_FLOW_M3H,   proc.grossFlowM3h);
    writeFloatToRegs(ModbusSlaveMap::REG_NET_OIL_FLOW_M3H, proc.netOilFlowM3h);
    writeFloatToRegs(ModbusSlaveMap::REG_WATER_FLOW_M3H,   proc.waterFlowM3h);
    writeFloatToRegs(ModbusSlaveMap::REG_WATER_CUT_PCT,    proc.waterCutPct);
    writeFloatToRegs(ModbusSlaveMap::REG_DENSITY_KGM3,     proc.densityKgM3);
    writeFloatToRegs(ModbusSlaveMap::REG_TEMPERATURE_C,    proc.temperatureC);
    writeFloatToRegs(ModbusSlaveMap::REG_COMP_OIL_DENS,    proc.compOilDensityKgM3);
    writeFloatToRegs(ModbusSlaveMap::REG_COMP_WATER_DENS,  proc.compWaterDensityKgM3);
    writeFloatToRegs(ModbusSlaveMap::REG_VCF,              proc.vcf);

    writeFloatToRegs(ModbusSlaveMap::REG_TOT_GROSS_M3,     static_cast<float>(tot.grossTotalM3));
    writeFloatToRegs(ModbusSlaveMap::REG_TOT_NET_OIL_M3,   static_cast<float>(tot.netOilTotalM3));
    writeFloatToRegs(ModbusSlaveMap::REG_TOT_WATER_M3,     static_cast<float>(tot.waterTotalM3));
    writeFloatToRegs(ModbusSlaveMap::REG_SHIFT_NET_OIL_M3, static_cast<float>(tot.shiftNetOilM3));
    writeFloatToRegs(ModbusSlaveMap::REG_SHIFT_WATER_M3,   static_cast<float>(tot.shiftWaterM3));

    writeFloatToRegs(ModbusSlaveMap::REG_AO1_MA, proc.dacMilliamps[0]);
    writeFloatToRegs(ModbusSlaveMap::REG_AO2_MA, proc.dacMilliamps[1]);
    writeFloatToRegs(ModbusSlaveMap::REG_AO3_MA, proc.dacMilliamps[2]);
    writeFloatToRegs(ModbusSlaveMap::REG_AO4_MA, proc.dacMilliamps[3]);

    s_shadowRegs[ModbusSlaveMap::REG_FAULT_MASK] = proc.faultMask;
    uint16_t relayMask = 0;
    for (uint8_t i = 0; i < 4; ++i) {
        if (proc.relayState[i]) relayMask |= (1U << i);
    }
    s_shadowRegs[ModbusSlaveMap::REG_RELAY_MASK]   = relayMask;
    s_shadowRegs[ModbusSlaveMap::REG_INPUT_MODE]   = static_cast<uint16_t>(cfg.inputMode);
    s_shadowRegs[ModbusSlaveMap::REG_METER_ONLINE] = proc.flowmeterOnline ? 1 : 0;
    s_shadowRegs[ModbusSlaveMap::REG_DATA_AGE_SEC] =
        static_cast<uint16_t>(proc.dataAgeSec > 65535 ? 65535 : proc.dataAgeSec);

    uint16_t hwHealth = 0;
    if (proc.framOk)          hwHealth |= (1U << 0);
    if (proc.rtcOk)           hwHealth |= (1U << 1);
    if (proc.dacOk)           hwHealth |= (1U << 2);
    if (proc.framCfgBackupOk) hwHealth |= (1U << 3);
    s_shadowRegs[ModbusSlaveMap::REG_HW_HEALTH_MASK] = hwHealth;

    writeU32ToRegs(ModbusSlaveMap::REG_UNIX_TIME_HI, proc.unixTime);
    writeU32ToRegs(ModbusSlaveMap::REG_OIL_PULSE_HI, tot.oilPulseCount);
    writeU32ToRegs(ModbusSlaveMap::REG_POLL_OK_HI,   proc.masterPollOkCount);
    writeU32ToRegs(ModbusSlaveMap::REG_POLL_ERR_HI,  proc.masterPollErrCount);

    writeFloatToRegs(ModbusSlaveMap::REG_REF_OIL_DENS,   cfg.oilDensityRefKgM3);
    writeFloatToRegs(ModbusSlaveMap::REG_REF_WATER_DENS, cfg.waterDensityRefKgM3);
    writeFloatToRegs(ModbusSlaveMap::REG_MASS_FLOW_KGH,  proc.massFlowKgH);
    s_shadowRegs[ModbusSlaveMap::REG_FLOW_INPUT_TYPE] = static_cast<uint16_t>(cfg.flowInputType);
    s_shadowRegs[ModbusSlaveMap::REG_CFG_BACKUP_OK]   = proc.framCfgBackupOk ? 1 : 0;

    xSemaphoreGive(s_regMutex);
}

} // namespace noc
