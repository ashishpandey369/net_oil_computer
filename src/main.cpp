#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>
#include <stdlib.h>

#include "pins.h"
#include "noc_types.h"
#include "core/system_state.h"
#include "core/config_manager.h"
#include "core/noc_math.h"
#include "drivers/i2c_bus.h"
#include "drivers/fram_storage.h"
#include "drivers/rtc_manager.h"
#include "drivers/analog_outputs.h"
#include "drivers/relay_outputs.h"
#include "drivers/keypad_leds.h"
#include "comms/modbus_master.h"
#include "comms/modbus_slave.h"
#include "ui/ui_manager.h"

using namespace noc;

namespace {

FramStorage         g_fram;
RtcManager          g_rtc;
AnalogOutputs       g_analog;
RelayOutputs        g_relays;
KeypadLeds          g_keypad;
ModbusMasterManager g_mbMaster;
ModbusSlaveManager  g_mbSlave;
UiManager           g_ui;

double g_pulseAccumM3 = 0.0;
char   g_cliBuf[128]{};
size_t g_cliLen = 0;

void printCliHelp() {
    Serial.println(F("\n=== NOC (Net Oil Computer) Bench CLI ==="));
    Serial.println(F("  status                    - Print live process, totalizer, and hardware status"));
    Serial.println(F("  mode sim | modbus         - Switch input source between Bench Sim & RS485 Port 1"));
    Serial.println(F("  flowtype mass | th | vol  - Set Coriolis input unit (kg/h, t/h, or m3/h)"));
    Serial.println(F("  sim <flow> <dens> <temp>  - Set 3-knob simulator values"));
    Serial.println(F("  rtc YYYY-MM-DD HH:MM:SS   - Set DS3231 Real-Time Clock"));
    Serial.println(F("  reset shift | all         - Reset batch/shift or cumulative FRAM totalizers"));
    Serial.println(F("  cfg backup|restore|export - Backup/restore config in FRAM or print JSON"));
    Serial.println(F("  i2cscan                   - Scan main I2C bus & TCA9548A channels 0..3"));
    Serial.println(F("  help                      - Show this command list"));
}

void runI2cScan() {
    Serial.println(F("--- I2C Bus Scan ---"));
    if (!I2cBus::lock(200)) {
        Serial.println(F("I2C lock timeout"));
        return;
    }
    if (I2cBus::isMuxPresent()) {
        I2cBus::disableMux();
    }
    for (uint8_t addr = 1; addr < 127; ++addr) {
        if (I2cBus::probe(addr, false)) {
            Serial.printf("  Main Bus: 0x%02X\n", addr);
        }
    }
    if (I2cBus::probe(I2C_ADDR_TCA9548A, false)) {
        for (uint8_t ch = 0; ch < 8; ++ch) {
            I2cBus::selectMuxChannel(ch);
            for (uint8_t addr = 0x58; addr <= 0x67; ++addr) {
                if (I2cBus::probe(addr, false)) {
                    Serial.printf("  TCA9548A Ch%u: 0x%02X\n", ch, addr);
                }
            }
        }
        I2cBus::disableMux();
    }
    I2cBus::unlock();
}

void handleCliLine(char* line) {
    while (*line == ' ' || *line == '\t') line++;
    if (*line == '\0') return;

    if (strcmp(line, "help") == 0) {
        printCliHelp();
    } else if (strcmp(line, "status") == 0) {
        NocConfig cfg{};
        ProcessData proc{};
        TotalizerData tot{};
        g_state.getConfig(cfg);
        g_state.getProcess(proc);
        g_state.getTotalizer(tot);
        char ts[24]{};
        RtcManager::formatTimestamp(proc.unixTime, ts, sizeof(ts));
        Serial.printf("\n[NOC %s] Mode=%s | Time=%s | Age=%lus | Faults=0x%04X\n",
                      NOC_FW_VERSION,
                      cfg.inputMode == InputSourceMode::BENCH_SIMULATOR ? "SIM" : "MODBUS",
                      ts, static_cast<unsigned long>(proc.dataAgeSec), proc.faultMask);
        Serial.printf("  Gross=%.2f m3/h (%.1f kg/h) | NetOil=%.2f m3/h | Water=%.2f m3/h | WC=%.2f%%\n",
                      proc.grossFlowM3h, proc.massFlowKgH, proc.netOilFlowM3h, proc.waterFlowM3h, proc.waterCutPct);
        Serial.printf("  MixDens=%.1f | DryOil(15C/@T)=%.1f/%.1f | Water(15C/@T)=%.1f/%.1f | Temp=%.1f C | VCF=%.4f\n",
                      proc.densityKgM3, cfg.oilDensityRefKgM3, proc.compOilDensityKgM3,
                      cfg.waterDensityRefKgM3, proc.compWaterDensityKgM3, proc.temperatureC, proc.vcf);
        Serial.printf("  Totals: Oil=%.3f m3 | Water=%.3f m3 | Gross=%.3f m3 | Pulses=%lu\n",
                      tot.netOilTotalM3, tot.waterTotalM3, tot.grossTotalM3,
                      static_cast<unsigned long>(tot.oilPulseCount));
        Serial.printf("  4-20mA [Gross,Oil,WC,Dens]: [%.2f, %.2f, %.2f, %.2f] mA | HW: FRAM=%d CfgBkup=%d RTC=%d DAC=%d\n",
                      proc.dacMilliamps[0], proc.dacMilliamps[1],
                      proc.dacMilliamps[2], proc.dacMilliamps[3],
                      proc.framOk, proc.framCfgBackupOk, proc.rtcOk, proc.dacOk);
    } else if (strncmp(line, "mode ", 5) == 0) {
        NocConfig cfg{};
        g_state.getConfig(cfg);
        if (strcmp(line + 5, "sim") == 0) {
            cfg.inputMode = InputSourceMode::BENCH_SIMULATOR;
            ConfigManager::save(cfg);
            g_state.setConfig(cfg);
            Serial.println(F("Switched to BENCH_SIMULATOR"));
        } else if (strcmp(line + 5, "modbus") == 0) {
            cfg.inputMode = InputSourceMode::MODBUS_FLOWMETER;
            ConfigManager::save(cfg);
            g_state.setConfig(cfg);
            Serial.println(F("Switched to RS485 MODBUS_FLOWMETER"));
        }
    } else if (strncmp(line, "flowtype ", 9) == 0) {
        NocConfig cfg{};
        g_state.getConfig(cfg);
        if (strcmp(line + 9, "mass") == 0)      cfg.flowInputType = FlowInputType::MASS_KGH;
        else if (strcmp(line + 9, "th") == 0)   cfg.flowInputType = FlowInputType::MASS_TH;
        else if (strcmp(line + 9, "vol") == 0)  cfg.flowInputType = FlowInputType::VOL_M3H;
        ConfigManager::save(cfg);
        g_state.setConfig(cfg);
        Serial.println(F("Flowmeter input type updated."));
    } else if (strncmp(line, "sim ", 4) == 0) {
        float flw = 0, dens = 0, tmp = 0;
        if (sscanf(line + 4, "%f %f %f", &flw, &dens, &tmp) == 3) {
            g_state.updateSimInputs(flw, dens, tmp);
            Serial.printf("Simulator updated: Flow=%.2f, Dens=%.1f kg/m3, Temp=%.1f C\n", flw, dens, tmp);
        } else {
            Serial.println(F("Usage: sim <flow> <density_kgm3> <temp_c>"));
        }
    } else if (strncmp(line, "rtc ", 4) == 0) {
        unsigned yr, mo, dy, hr, mn, sc;
        if (sscanf(line + 4, "%u-%u-%u %u:%u:%u", &yr, &mo, &dy, &hr, &mn, &sc) == 6) {
            if (g_rtc.setDateTime(yr, mo, dy, hr, mn, sc)) Serial.println(F("DS3231 RTC updated."));
            else Serial.println(F("DS3231 RTC not detected."));
        } else {
            Serial.println(F("Usage: rtc YYYY-MM-DD HH:MM:SS"));
        }
    } else if (strcmp(line, "reset shift") == 0) {
        g_state.requestResetShiftTotals();
        Serial.println(F("Batch/shift totalizers reset queued."));
    } else if (strcmp(line, "reset all") == 0) {
        g_state.requestResetAllTotals();
        Serial.println(F("All totalizers reset queued."));
    } else if (strcmp(line, "cfg backup") == 0) {
        g_state.requestConfigBackup();
        Serial.println(F("FRAM config backup queued."));
    } else if (strcmp(line, "cfg restore") == 0) {
        g_state.requestConfigRestore();
        Serial.println(F("FRAM config restore queued."));
    } else if (strcmp(line, "cfg export") == 0) {
        NocConfig cfg{};
        g_state.getConfig(cfg);
        Serial.printf("{\"refTempC\":%.1f,\"oilDensityRef\":%.1f,\"waterDensityRef\":%.1f,"
                      "\"oilAlpha\":%.5f,\"hiWcPct\":%.1f,\"gasTol\":%.1f,\"pulseVol\":%.3f,"
                      "\"flowType\":%u,\"meterId\":%u,\"slaveId\":%u}\n",
                      cfg.refTempC, cfg.oilDensityRefKgM3, cfg.waterDensityRefKgM3,
                      cfg.oilThermalExpPerC, cfg.hiWaterCutPct, cfg.gasDensityTolKgM3,
                      cfg.oilPulseVolumeM3, static_cast<unsigned>(cfg.flowInputType),
                      cfg.meterSlaveId, cfg.slaveId);
    } else if (strcmp(line, "i2cscan") == 0) {
        runI2cScan();
    } else {
        Serial.println(F("Unknown command. Type 'help'."));
    }
}

void pollSerialCli() {
    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\r' || c == '\n') {
            if (g_cliLen > 0) {
                g_cliBuf[g_cliLen] = '\0';
                handleCliLine(g_cliBuf);
                g_cliLen = 0;
            }
        } else if (g_cliLen + 1 < sizeof(g_cliBuf)) {
            g_cliBuf[g_cliLen++] = c;
        }
    }
}

void commTask(void* pvParameters) {
    (void)pvParameters;
    uint32_t lastShadowSyncMs = 0;

    for (;;) {
        const uint32_t nowMs = millis();
        NocConfig cfg{};
        g_state.getConfig(cfg);

        g_mbMaster.reconfigure(cfg);
        g_mbSlave.reconfigure(cfg);
        g_mbMaster.loop(cfg, nowMs);

        if ((nowMs - lastShadowSyncMs) >= 100) {
            lastShadowSyncMs = nowMs;
            ProcessData proc{};
            TotalizerData tot{};
            g_state.getProcess(proc);
            g_state.getTotalizer(tot);
            g_mbSlave.syncShadowRegisters(cfg, proc, tot);
        }

        pollSerialCli();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void processTask(void* pvParameters) {
    (void)pvParameters;
    uint32_t lastStepMs = millis();
    uint32_t lastFramSaveMs = millis();
    uint16_t prevFaultMask = FaultBit::NONE;

    for (;;) {
        const uint32_t nowMs = millis();
        const double deltaSec = static_cast<double>(nowMs - lastStepMs) / 1000.0;
        lastStepMs = nowMs;

        NocConfig cfg{};
        ProcessData proc{};
        TotalizerData tot{};
        g_state.getConfig(cfg);
        g_state.getProcess(proc);
        g_state.getTotalizer(tot);

        if (g_state.consumeResetShiftTotals()) {
            tot.shiftNetOilM3 = 0.0;
            tot.shiftWaterM3  = 0.0;
            g_state.pushEvent(5, proc.faultMask, proc.waterCutPct, g_rtc.getUnixTime());
        }
        if (g_state.consumeResetAllTotals()) {
            tot.grossTotalM3  = 0.0;
            tot.netOilTotalM3 = 0.0;
            tot.waterTotalM3  = 0.0;
            tot.shiftNetOilM3 = 0.0;
            tot.shiftWaterM3  = 0.0;
            tot.oilPulseCount = 0;
            g_pulseAccumM3 = 0.0;
            g_fram.saveTotalizers(tot);
            g_state.pushEvent(5, proc.faultMask, proc.waterCutPct, g_rtc.getUnixTime());
        }
        if (g_state.consumeSpareRelayToggle()) {
            g_relays.toggleSpare();
        }
        if (g_state.consumeConfigBackup()) {
            if (g_fram.backupConfig(cfg)) {
                g_state.pushEvent(7, proc.faultMask, proc.waterCutPct, g_rtc.getUnixTime());
            }
        }
        if (g_state.consumeConfigRestore()) {
            NocConfig restored{};
            if (g_fram.restoreConfig(restored)) {
                ConfigManager::save(restored);
                g_state.setConfig(restored);
                cfg = restored;
                g_state.pushEvent(7, proc.faultMask, proc.waterCutPct, g_rtc.getUnixTime());
            }
        }

        proc.unixTime        = g_rtc.getUnixTime();
        proc.rtcTempC        = g_rtc.getTemperatureC();
        proc.rtcOk           = g_rtc.isOk();
        proc.framOk          = g_fram.isOk();
        proc.framCfgBackupOk = g_fram.hasConfigBackup();
        proc.dataAgeSec      = (proc.lastMeterRxMs > 0) ? ((nowMs - proc.lastMeterRxMs) / 1000UL) : 9999;

        if (cfg.inputMode == InputSourceMode::BENCH_SIMULATOR) {
            proc.faultMask |= FaultBit::SIMULATOR_ACT;
            proc.faultMask &= ~FaultBit::FLOWMETER_COMM;
        } else {
            proc.faultMask &= ~FaultBit::SIMULATOR_ACT;
            if (!proc.flowmeterOnline) proc.faultMask |= FaultBit::FLOWMETER_COMM;
            else                       proc.faultMask &= ~FaultBit::FLOWMETER_COMM;
        }

        if (!proc.framOk) proc.faultMask |= FaultBit::FRAM_ERROR;
        else              proc.faultMask &= ~FaultBit::FRAM_ERROR;

        if (!proc.rtcOk || g_rtc.lostPower()) proc.faultMask |= FaultBit::RTC_ERROR;
        else                                  proc.faultMask &= ~FaultBit::RTC_ERROR;

        NocMath::computeProcess(cfg, proc);
        NocMath::integrateTotalizers(deltaSec, proc, tot, g_pulseAccumM3);

        const bool dacOk = g_analog.update(cfg, proc);
        if (!dacOk) proc.faultMask |= FaultBit::DAC_ERROR;
        else        proc.faultMask &= ~FaultBit::DAC_ERROR;

        g_relays.update(cfg, proc, tot, g_pulseAccumM3, nowMs);

        if ((proc.faultMask & FaultBit::FLOWMETER_COMM) && !(prevFaultMask & FaultBit::FLOWMETER_COMM)) {
            g_state.pushEvent(2, proc.faultMask, proc.waterCutPct, proc.unixTime);
        } else if (!(proc.faultMask & FaultBit::FLOWMETER_COMM) && (prevFaultMask & FaultBit::FLOWMETER_COMM)) {
            g_state.pushEvent(3, proc.faultMask, proc.waterCutPct, proc.unixTime);
        }
        if ((proc.faultMask & FaultBit::HIGH_WATER_CUT) && !(prevFaultMask & FaultBit::HIGH_WATER_CUT)) {
            g_state.pushEvent(4, proc.faultMask, proc.waterCutPct, proc.unixTime);
        }
        if ((proc.faultMask & FaultBit::ENTRAINED_GAS) && !(prevFaultMask & FaultBit::ENTRAINED_GAS)) {
            g_state.pushEvent(6, proc.faultMask, proc.waterCutPct, proc.unixTime);
        }
        prevFaultMask = proc.faultMask;

        if ((nowMs - lastFramSaveMs) >= 1000) {
            lastFramSaveMs = nowMs;
            tot.lastSaveUnix = proc.unixTime;
            g_fram.saveTotalizers(tot);
        }

        g_state.setProcess(proc);
        g_state.setTotalizer(tot);

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void uiTask(void* pvParameters) {
    (void)pvParameters;
    for (;;) {
        const uint32_t nowMs = millis();
        KeyId key = g_keypad.pollKey(nowMs);
        g_ui.update(key, nowMs);

        NocConfig cfg{};
        ProcessData proc{};
        g_state.getConfig(cfg);
        g_state.getProcess(proc);

        const bool simMode = (cfg.inputMode == InputSourceMode::BENCH_SIMULATOR);
        const bool commOk  = simMode ? true : proc.flowmeterOnline;
        const bool faultActive = (proc.faultMask & ~FaultBit::SIMULATOR_ACT) != 0;
        g_keypad.updateStatusLeds(commOk, faultActive, simMode, nowMs);

        vTaskDelay(pdMS_TO_TICKS(25));
    }
}

} // namespace

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println(F("\nBooting Net Oil Computer (NOC) Controller - ESP32-S3 N16R8"));

    g_state.init();

    NocConfig cfg{};
    ConfigManager::load(cfg);
    g_state.setConfig(cfg);

    I2cBus::init();
    g_fram.init();
    g_rtc.init();
    g_analog.init();
    g_relays.init();
    g_keypad.init();

    TotalizerData tot{};
    g_fram.loadTotalizers(tot);
    g_state.setTotalizer(tot);

    ProcessData proc{};
    proc.framOk          = g_fram.isOk();
    proc.framCfgBackupOk = g_fram.hasConfigBackup();
    proc.rtcOk           = g_rtc.isOk();
    proc.dacOk           = g_analog.isAllOk();
    proc.unixTime        = g_rtc.getUnixTime();
    g_state.setProcess(proc);
    g_state.pushEvent(1, 0, 0.0f, proc.unixTime);

    g_mbMaster.init(cfg);
    g_mbSlave.init(cfg);
    g_ui.init(cfg);

    xTaskCreatePinnedToCore(commTask,    "NOC_Comm",    6144, nullptr, 2, nullptr, 0);
    xTaskCreatePinnedToCore(processTask, "NOC_Process", 6144, nullptr, 3, nullptr, 1);
    xTaskCreatePinnedToCore(uiTask,      "NOC_UI",      8192, nullptr, 1, nullptr, 1);

    printCliHelp();
}

void loop() {
    vTaskDelay(pdMS_TO_TICKS(1000));
}
