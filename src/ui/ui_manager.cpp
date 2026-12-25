#include "ui_manager.h"
#include "core/system_state.h"
#include "core/config_manager.h"
#include "drivers/rtc_manager.h"
#include <stdio.h>
#include <string.h>

namespace noc {

namespace {
// Industrial Dark Theme Colors (RGB565 via lgfx::color565)
constexpr uint32_t COL_BG       = 0x0B121E; // Deep slate navy
constexpr uint32_t COL_PANEL    = 0x132033; // Card background
constexpr uint32_t COL_PANEL_HI = 0x1D304A; // Highlighted row / tab
constexpr uint32_t COL_BORDER   = 0x2B4366;
constexpr uint32_t COL_TEXT     = 0xF1F5F9;
constexpr uint32_t COL_MUTED    = 0x8BA3C7;
constexpr uint32_t COL_CYAN     = 0x22D3EE;
constexpr uint32_t COL_GREEN    = 0x22C55E;
constexpr uint32_t COL_AMBER    = 0xF59E0B;
constexpr uint32_t COL_RED      = 0xEF4444;
constexpr uint32_t COL_BLUE     = 0x3B82F6;

constexpr int8_t SETTINGS_COUNT = 12;

const char* varShortName(AnalogOutputVar v) {
    switch (v) {
        case AnalogOutputVar::NET_OIL_FLOW:  return "NET OIL";
        case AnalogOutputVar::WATER_CUT_PCT: return "WATER CUT";
        case AnalogOutputVar::GROSS_FLOW:    return "GROSS FLW";
        case AnalogOutputVar::WATER_FLOW:    return "WATER FLW";
        case AnalogOutputVar::DENSITY:       return "DENSITY";
        case AnalogOutputVar::TEMPERATURE:   return "TEMP";
        default:                             return "UNK";
    }
}

const char* floatOrderName(FloatByteOrder o) {
    switch (o) {
        case FloatByteOrder::ABCD: return "ABCD";
        case FloatByteOrder::CDAB: return "CDAB";
        case FloatByteOrder::BADC: return "BADC";
        case FloatByteOrder::DCBA: return "DCBA";
        default:                   return "ABCD";
    }
}

const char* eventCodeName(uint8_t c) {
    switch (c) {
        case 1: return "BOOT";
        case 2: return "COMM LOSS";
        case 3: return "COMM OK";
        case 4: return "HI-WC TRIP";
        case 5: return "TOT RESET";
        default: return "EVENT";
    }
}
} // namespace

void UiManager::init(NocConfig& cfg) {
    lcd_.init();
    lcd_.setRotation(1); // Landscape 480x320
    lcd_.setBrightness(220);

    if (cfg.touchCalibrated) {
        lcd_.setTouchCalibrate(cfg.touchCalData);
    }

    // Allocate 480x320 16-bit offscreen sprite in 8MB OPI PSRAM for flicker-free rendering
    canvas_.setPsram(true);
    canvas_.setColorDepth(16);
    spriteReady_ = canvas_.createSprite(480, 320);

    editCfg_ = cfg;
    toastMsg_[0] = '\0';
}

void UiManager::showToast(const char* msg, uint32_t nowMs) {
    snprintf(toastMsg_, sizeof(toastMsg_), "%s", msg);
    toastEndMs_ = nowMs + 2200;
}

void UiManager::runTouchCalibration() {
    uint16_t calData[8]{};
    lcd_.fillScreen(COL_BG);
    lcd_.setTextColor(COL_TEXT, COL_BG);
    lcd_.setTextDatum(MC_DATUM);
    lcd_.drawString("Touch each corner crosshair to calibrate", 240, 150, 2);
    lcd_.calibrateTouch(calData, COL_CYAN, COL_BG, 18);

    NocConfig cfg{};
    g_state.getConfig(cfg);
    memcpy(cfg.touchCalData, calData, sizeof(calData));
    cfg.touchCalibrated = true;
    ConfigManager::save(cfg);
    g_state.setConfig(cfg);
    editCfg_ = cfg;
    showToast("Touch Calibrated & Saved", millis());
}

void UiManager::update(KeyId key, uint32_t nowMs) {
    // Poll hardware keypad
    if (key != KeyId::NONE) {
        handleKey(key, nowMs);
    }

    // Poll XPT2046 resistive touch with edge-trigger debounce
    uint16_t tx = 0, ty = 0;
    bool touched = lcd_.getTouch(&tx, &ty);
    if (touched && !wasTouched_ && (nowMs - lastTouchMs_) > 160) {
        lastTouchMs_ = nowMs;
        handleTouch(tx, ty, nowMs);
    }
    wasTouched_ = touched;

    // Render at ~10 Hz (100 ms) or immediately on interaction
    if ((nowMs - lastDrawMs_) >= 100 || key != KeyId::NONE) {
        lastDrawMs_ = nowMs;
        NocConfig cfg{};
        ProcessData proc{};
        TotalizerData tot{};
        g_state.getConfig(cfg);
        g_state.getProcess(proc);
        g_state.getTotalizer(tot);
        render(cfg, proc, tot, nowMs);
    }
}

void UiManager::handleKey(KeyId key, uint32_t nowMs) {
    if (key == KeyId::MENU) {
        editingSetting_ = false;
        screen_ = static_cast<UiScreen>((static_cast<uint8_t>(screen_) + 1) % 4);
        selectedRow_ = 0;
        if (screen_ == UiScreen::SETTINGS) {
            g_state.getConfig(editCfg_);
        }
        return;
    }

    if (screen_ == UiScreen::IO_AND_SIM) {
        if (key == KeyId::UP) {
            selectedRow_ = (selectedRow_ + 3) % 4;
        } else if (key == KeyId::DOWN) {
            selectedRow_ = (selectedRow_ + 1) % 4;
        } else if (key == KeyId::LEFT || key == KeyId::RIGHT) {
            int8_t dir = (key == KeyId::RIGHT) ? 1 : -1;
            NocConfig cfg{};
            g_state.getConfig(cfg);
            if (selectedRow_ == 0) {
                cfg.simGrossFlowM3h = constrain(cfg.simGrossFlowM3h + dir * 2.5f, 0.0f, 150.0f);
            } else if (selectedRow_ == 1) {
                cfg.simDensityKgM3 = constrain(cfg.simDensityKgM3 + dir * 5.0f, 700.0f, 1100.0f);
            } else if (selectedRow_ == 2) {
                cfg.simTempC = constrain(cfg.simTempC + dir * 1.0f, -10.0f, 120.0f);
            } else if (selectedRow_ == 3) {
                cfg.inputMode = (cfg.inputMode == InputSourceMode::BENCH_SIMULATOR)
                                    ? InputSourceMode::MODBUS_FLOWMETER
                                    : InputSourceMode::BENCH_SIMULATOR;
                ConfigManager::save(cfg);
            }
            g_state.setConfig(cfg);
        } else if (key == KeyId::ENTER && selectedRow_ == 3) {
            g_state.requestSpareRelayToggle();
            showToast("Spare Relay Toggled", nowMs);
        }
        return;
    }

    if (screen_ == UiScreen::SETTINGS) {
        if (key == KeyId::UP) {
            editingSetting_ = false;
            selectedRow_ = (selectedRow_ + SETTINGS_COUNT - 1) % SETTINGS_COUNT;
        } else if (key == KeyId::DOWN) {
            editingSetting_ = false;
            selectedRow_ = (selectedRow_ + 1) % SETTINGS_COUNT;
        } else if (key == KeyId::LEFT) {
            adjustSetting(-1, nowMs);
        } else if (key == KeyId::RIGHT) {
            adjustSetting(+1, nowMs);
        } else if (key == KeyId::ENTER) {
            executeSettingAction(nowMs);
        }
    }
}

void UiManager::handleTouch(uint16_t tx, uint16_t ty, uint32_t nowMs) {
    // Bottom Navigation Bar (y >= 288)
    if (ty >= 288) {
        uint8_t tab = tx / 120;
        if (tab > 3) tab = 3;
        screen_ = static_cast<UiScreen>(tab);
        selectedRow_ = 0;
        editingSetting_ = false;
        if (screen_ == UiScreen::SETTINGS) {
            g_state.getConfig(editCfg_);
        }
        return;
    }

    if (screen_ == UiScreen::IO_AND_SIM) {
        // Right panel simulator controls: x in [245..475]
        if (tx >= 245 && ty >= 40 && ty <= 280) {
            NocConfig cfg{};
            g_state.getConfig(cfg);
            if (ty >= 75 && ty < 120) {
                float delta = (tx < 360) ? -2.5f : +2.5f;
                cfg.simGrossFlowM3h = constrain(cfg.simGrossFlowM3h + delta, 0.0f, 150.0f);
                g_state.setConfig(cfg);
            } else if (ty >= 122 && ty < 167) {
                float delta = (tx < 360) ? -5.0f : +5.0f;
                cfg.simDensityKgM3 = constrain(cfg.simDensityKgM3 + delta, 700.0f, 1100.0f);
                g_state.setConfig(cfg);
            } else if (ty >= 169 && ty < 214) {
                float delta = (tx < 360) ? -1.0f : +1.0f;
                cfg.simTempC = constrain(cfg.simTempC + delta, -10.0f, 120.0f);
                g_state.setConfig(cfg);
            } else if (ty >= 220 && ty < 270) {
                if (tx < 360) {
                    cfg.inputMode = (cfg.inputMode == InputSourceMode::BENCH_SIMULATOR)
                                        ? InputSourceMode::MODBUS_FLOWMETER
                                        : InputSourceMode::BENCH_SIMULATOR;
                    ConfigManager::save(cfg);
                    g_state.setConfig(cfg);
                    showToast(cfg.inputMode == InputSourceMode::BENCH_SIMULATOR
                                  ? "Mode: Bench Simulator"
                                  : "Mode: RS-485 Modbus", nowMs);
                } else {
                    g_state.requestSpareRelayToggle();
                    showToast("Spare Relay Toggled", nowMs);
                }
            }
        }
        return;
    }

    if (screen_ == UiScreen::SETTINGS && ty >= 38 && ty < 284) {
        int8_t pageStart = (selectedRow_ / 6) * 6;
        int8_t clickedOffset = (ty - 40) / 40;
        if (clickedOffset >= 0 && clickedOffset < 6) {
            int8_t idx = pageStart + clickedOffset;
            if (idx < SETTINGS_COUNT) {
                selectedRow_ = idx;
                if (tx >= 290 && tx < 380) {
                    adjustSetting(-1, nowMs);
                } else if (tx >= 380) {
                    if (idx >= 8) {
                        executeSettingAction(nowMs);
                    } else {
                        adjustSetting(+1, nowMs);
                    }
                } else if (idx >= 8) {
                    executeSettingAction(nowMs);
                }
            }
        }
    }
}

void UiManager::adjustSetting(int8_t dir, uint32_t nowMs) {
    (void)nowMs;
    switch (selectedRow_) {
        case 0:
            editCfg_.inputMode = (editCfg_.inputMode == InputSourceMode::BENCH_SIMULATOR)
                                     ? InputSourceMode::MODBUS_FLOWMETER
                                     : InputSourceMode::BENCH_SIMULATOR;
            break;
        case 1:
            editCfg_.oilDensityRefKgM3 = constrain(editCfg_.oilDensityRefKgM3 + dir * 2.5f, 650.0f, 980.0f);
            break;
        case 2:
            editCfg_.waterDensityRefKgM3 = constrain(editCfg_.waterDensityRefKgM3 + dir * 2.5f, 950.0f, 1150.0f);
            break;
        case 3:
            editCfg_.oilThermalExpPerC = constrain(editCfg_.oilThermalExpPerC + dir * 0.00005f, 0.0001f, 0.0020f);
            break;
        case 4:
            editCfg_.hiWaterCutPct = constrain(editCfg_.hiWaterCutPct + dir * 1.0f, 5.0f, 95.0f);
            break;
        case 5:
            editCfg_.oilPulseVolumeM3 = constrain(editCfg_.oilPulseVolumeM3 + dir * 0.05f, 0.01f, 5.0f);
            break;
        case 6:
            editCfg_.meterSlaveId = static_cast<uint8_t>(constrain(static_cast<int>(editCfg_.meterSlaveId) + dir, 1, 247));
            break;
        case 7:
            editCfg_.floatOrder = static_cast<FloatByteOrder>((static_cast<uint8_t>(editCfg_.floatOrder) + 4 + dir) % 4);
            break;
        default:
            break;
    }
}

void UiManager::executeSettingAction(uint32_t nowMs) {
    switch (selectedRow_) {
        case 8:
            ConfigManager::save(editCfg_);
            g_state.setConfig(editCfg_);
            showToast("Settings Saved to NVS", nowMs);
            break;
        case 9:
            g_state.requestResetShiftTotals();
            showToast("Shift Totals Reset", nowMs);
            break;
        case 10:
            g_state.requestResetAllTotals();
            showToast("All Totals Reset", nowMs);
            break;
        case 11:
            runTouchCalibration();
            break;
        default:
            adjustSetting(+1, nowMs);
            break;
    }
}

void UiManager::render(const NocConfig& cfg, const ProcessData& proc, const TotalizerData& tot, uint32_t nowMs) {
    LovyanGFX& g = spriteReady_ ? static_cast<LovyanGFX&>(canvas_) : static_cast<LovyanGFX&>(lcd_);
    g.fillScreen(COL_BG);

    drawHeader(g, cfg, proc);

    switch (screen_) {
        case UiScreen::DASHBOARD:  drawDashboard(g, cfg, proc, tot); break;
        case UiScreen::IO_AND_SIM: drawIoAndSim(g, cfg, proc);       break;
        case UiScreen::SETTINGS:   drawSettings(g);                  break;
        case UiScreen::LOGS:       drawLogs(g, cfg, proc);           break;
    }

    drawNavBar(g);

    if (toastMsg_[0] != '\0' && static_cast<int32_t>(toastEndMs_ - nowMs) > 0) {
        g.fillRoundRect(110, 248, 260, 28, 6, COL_BLUE);
        g.drawRoundRect(110, 248, 260, 28, 6, COL_TEXT);
        g.setTextColor(COL_TEXT);
        g.setTextDatum(MC_DATUM);
        g.drawString(toastMsg_, 240, 262, 2);
    }

    if (spriteReady_) {
        canvas_.pushSprite(0, 0);
    }
}

void UiManager::drawHeader(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc) {
    g.fillRect(0, 0, 480, 30, 0x0F1B2D);
    g.drawFastHLine(0, 30, 480, COL_BORDER);

    g.setTextDatum(ML_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("NOC", 8, 15, 2);

    // Source / Link Badge
    uint32_t linkCol = COL_BLUE;
    const char* linkTxt = "SIMULATOR";
    if (cfg.inputMode == InputSourceMode::MODBUS_FLOWMETER) {
        linkCol = proc.flowmeterOnline ? COL_GREEN : COL_RED;
        linkTxt = proc.flowmeterOnline ? "METER OK" : "COMM LOSS";
    }
    g.fillRoundRect(52, 5, 92, 20, 4, linkCol);
    g.setTextDatum(MC_DATUM);
    g.setTextColor(COL_BG);
    g.drawString(linkTxt, 98, 15, 1);

    // Fault / Alarm Pill
    const uint16_t activeAlarms = proc.faultMask & ~FaultBit::SIMULATOR_ACT;
    if (activeAlarms == 0) {
        g.fillRoundRect(152, 5, 118, 20, 4, 0x113624);
        g.drawRoundRect(152, 5, 118, 20, 4, COL_GREEN);
        g.setTextColor(COL_GREEN);
        g.drawString("SYS NORMAL", 211, 15, 1);
    } else {
        g.fillRoundRect(152, 5, 118, 20, 4, COL_RED);
        g.setTextColor(COL_TEXT);
        const char* fStr = (activeAlarms & FaultBit::FLOWMETER_COMM) ? "FAULT: COMM"
                         : (activeAlarms & FaultBit::HIGH_WATER_CUT) ? "ALARM: HI-WC"
                                                                     : "FAULT ACTIVE";
        g.drawString(fStr, 211, 15, 1);
    }

    // RTC Clock + Data Age
    char ts[24]{};
    RtcManager::formatTimestamp(proc.unixTime, ts, sizeof(ts));
    char rightStr[32]{};
    snprintf(rightStr, sizeof(rightStr), "%s | %lus", ts + 11, static_cast<unsigned long>(proc.dataAgeSec));
    g.setTextDatum(MR_DATUM);
    g.setTextColor(COL_TEXT);
    g.drawString(rightStr, 472, 15, 2);
}

void UiManager::drawNavBar(LovyanGFX& g) {
    static const char* TABS[4] = {"DASHBOARD", "I/O & SIM", "SETTINGS", "LOGS"};
    g.fillRect(0, 288, 480, 32, 0x0D1626);
    g.drawFastHLine(0, 288, 480, COL_BORDER);
    for (uint8_t i = 0; i < 4; ++i) {
        const int x = i * 120;
        const bool active = (static_cast<uint8_t>(screen_) == i);
        g.fillRect(x + 2, 290, 116, 28, active ? COL_PANEL_HI : 0x0F1B2D);
        g.drawRect(x + 2, 290, 116, 28, active ? COL_CYAN : COL_BORDER);
        g.setTextDatum(MC_DATUM);
        g.setTextColor(active ? COL_CYAN : COL_MUTED);
        g.drawString(TABS[i], x + 60, 304, 2);
    }
}

void UiManager::drawDashboard(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc, const TotalizerData& tot) {
    char buf[48]{};

    // --- Hero Card 1: Net Oil Flow ---
    g.fillRoundRect(8, 36, 228, 86, 6, COL_PANEL);
    g.drawRoundRect(8, 36, 228, 86, 6, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_MUTED);
    g.drawString("NET OIL FLOW (m3/h)", 16, 42, 2);
    snprintf(buf, sizeof(buf), "%.2f", proc.netOilFlowM3h);
    g.setTextColor(COL_CYAN);
    g.drawString(buf, 16, 64, 6);

    // --- Hero Card 2: Water Cut (%) ---
    const bool hiWc = (proc.faultMask & FaultBit::HIGH_WATER_CUT) != 0;
    const uint32_t wcCol = hiWc ? COL_RED : (proc.waterCutPct > cfg.hiWaterCutPct * 0.8f ? COL_AMBER : COL_GREEN);
    g.fillRoundRect(244, 36, 228, 86, 6, COL_PANEL);
    g.drawRoundRect(244, 36, 228, 86, 6, hiWc ? COL_RED : COL_BORDER);
    g.setTextColor(COL_MUTED);
    g.drawString("WATER CUT (%)", 252, 42, 2);
    snprintf(buf, sizeof(buf), "%.1f%%", proc.waterCutPct);
    g.setTextColor(wcCol);
    g.drawString(buf, 252, 62, 6);

    // Water Cut Progress Bar + HI-WC Setpoint Marker
    g.fillRect(252, 108, 212, 8, 0x0A111C);
    int barW = static_cast<int>((constrain(proc.waterCutPct, 0.0f, 100.0f) / 100.0f) * 212.0f);
    g.fillRect(252, 108, barW, 8, wcCol);
    int tripX = 252 + static_cast<int>((constrain(cfg.hiWaterCutPct, 0.0f, 100.0f) / 100.0f) * 212.0f);
    g.drawFastVLine(tripX, 105, 14, COL_TEXT);

    // --- Middle Row: 4 Live Metric Cards ---
    struct Metric { const char* title; const char* unit; float val; const char* fmt; uint32_t col; };
    Metric metrics[4] = {
        {"GROSS FLOW", "m3/h",  proc.grossFlowM3h, "%.2f", COL_TEXT},
        {"WATER FLOW", "m3/h",  proc.waterFlowM3h, "%.2f", COL_BLUE},
        {"DENSITY",    "kg/m3", proc.densityKgM3,  "%.1f", COL_AMBER},
        {"TEMP",       "deg C", proc.temperatureC, "%.1f", COL_TEXT}
    };
    for (int i = 0; i < 4; ++i) {
        int x = 8 + i * 118;
        g.fillRoundRect(x, 128, 112, 62, 5, COL_PANEL);
        g.drawRoundRect(x, 128, 112, 62, 5, COL_BORDER);
        g.setTextDatum(TL_DATUM);
        g.setTextColor(COL_MUTED);
        g.drawString(metrics[i].title, x + 6, 133, 1);
        snprintf(buf, sizeof(buf), metrics[i].fmt, metrics[i].val);
        g.setTextColor(metrics[i].col);
        g.drawString(buf, x + 6, 147, 4);
        g.setTextColor(COL_MUTED);
        g.drawString(metrics[i].unit, x + 6, 174, 1);
    }

    // --- Totalizers Panel (FRAM-backed) ---
    g.fillRoundRect(8, 196, 464, 54, 5, COL_PANEL);
    g.drawRoundRect(8, 196, 464, 54, 5, COL_BORDER);
    g.setTextColor(COL_MUTED);
    g.drawString("TOTALIZERS (FRAM)", 16, 200, 1);

    snprintf(buf, sizeof(buf), "NET OIL: %.2f m3", tot.netOilTotalM3);
    g.setTextColor(COL_CYAN);
    g.drawString(buf, 16, 214, 2);

    snprintf(buf, sizeof(buf), "WATER: %.2f m3", tot.waterTotalM3);
    g.setTextColor(COL_BLUE);
    g.drawString(buf, 176, 214, 2);

    snprintf(buf, sizeof(buf), "GROSS: %.2f m3", tot.grossTotalM3);
    g.setTextColor(COL_TEXT);
    g.drawString(buf, 324, 214, 2);

    snprintf(buf, sizeof(buf), "SHIFT OIL: %.2f m3  |  PULSES: %lu  |  VCF: %.4f",
             tot.shiftNetOilM3, static_cast<unsigned long>(tot.oilPulseCount), proc.vcf);
    g.setTextColor(COL_MUTED);
    g.drawString(buf, 16, 234, 1);

    // --- Bottom Strip: 4-20 mA & Relay Mini Indicators ---
    g.fillRoundRect(8, 255, 464, 28, 4, 0x0F1B2D);
    g.drawRoundRect(8, 255, 464, 28, 4, COL_BORDER);
    g.setTextDatum(ML_DATUM);
    for (int i = 0; i < 4; ++i) {
        snprintf(buf, sizeof(buf), "AO%d:%.1fmA", i + 1, proc.dacMilliamps[i]);
        g.setTextColor(proc.dacOk ? COL_GREEN : COL_AMBER);
        g.drawString(buf, 14 + i * 76, 269, 1);
    }
    const char* rNames[4] = {"R1", "R2", "R3", "R4"};
    for (int i = 0; i < 4; ++i) {
        int rx = 328 + i * 35;
        g.fillRoundRect(rx, 260, 30, 18, 3, proc.relayState[i] ? COL_AMBER : 0x1E293B);
        g.setTextDatum(MC_DATUM);
        g.setTextColor(proc.relayState[i] ? COL_BG : COL_MUTED);
        g.drawString(rNames[i], rx + 15, 269, 1);
    }
}

void UiManager::drawIoAndSim(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc) {
    char buf[48]{};

    // Left Column: 4-20 mA Channels + Relays
    g.fillRoundRect(8, 36, 230, 246, 6, COL_PANEL);
    g.drawRoundRect(8, 36, 230, 246, 6, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("4-20 mA OUTPUTS (MCP4725)", 16, 42, 2);

    for (int i = 0; i < 4; ++i) {
        int y = 66 + i * 36;
        snprintf(buf, sizeof(buf), "Ch%d %s", i + 1, varShortName(cfg.analogCh[i].variable));
        g.setTextColor(COL_TEXT);
        g.drawString(buf, 16, y, 1);

        snprintf(buf, sizeof(buf), "%.2f mA (%u)", proc.dacMilliamps[i], proc.dacCounts[i]);
        g.setTextDatum(TR_DATUM);
        g.setTextColor(COL_GREEN);
        g.drawString(buf, 228, y, 1);
        g.setTextDatum(TL_DATUM);

        g.fillRect(16, y + 13, 212, 10, 0x0A111C);
        float frac = constrain((proc.dacMilliamps[i] - 4.0f) / 16.0f, 0.0f, 1.0f);
        g.fillRect(16, y + 13, static_cast<int>(frac * 212.0f), 10, COL_BLUE);
    }

    g.setTextColor(COL_CYAN);
    g.drawString("RELAY OUTPUTS", 16, 212, 2);
    const char* rLbl[4] = {"R1:FAULT", "R2:HI-WC", "R3:PULSE", "R4:SPARE"};
    for (int i = 0; i < 4; ++i) {
        int rx = 16 + (i % 2) * 108;
        int ry = 234 + (i / 2) * 22;
        g.fillRoundRect(rx, ry, 102, 18, 3, proc.relayState[i] ? COL_AMBER : 0x1E293B);
        g.setTextDatum(MC_DATUM);
        g.setTextColor(proc.relayState[i] ? COL_BG : COL_MUTED);
        g.drawString(rLbl[i], rx + 51, ry + 9, 1);
    }

    // Right Column: 3-Knob Bench Simulator Controls
    g.fillRoundRect(244, 36, 228, 246, 6, COL_PANEL);
    g.drawRoundRect(244, 36, 228, 246, 6, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("3-KNOB BENCH SIMULATOR", 252, 42, 2);

    struct SimRow { const char* name; float val; const char* unit; };
    SimRow rows[3] = {
        {"Flow",    cfg.simGrossFlowM3h, "m3/h"},
        {"Density", cfg.simDensityKgM3,  "kg/m3"},
        {"Temp",    cfg.simTempC,        "C"}
    };
    for (int i = 0; i < 3; ++i) {
        int y = 74 + i * 48;
        bool sel = (selectedRow_ == i);
        g.fillRoundRect(252, y, 212, 40, 4, sel ? COL_PANEL_HI : 0x0F1B2D);
        g.drawRoundRect(252, y, 212, 40, 4, sel ? COL_CYAN : COL_BORDER);

        g.setTextDatum(MC_DATUM);
        g.setTextColor(COL_AMBER);
        g.drawString("-", 270, y + 20, 4);
        g.drawString("+", 446, y + 20, 4);

        snprintf(buf, sizeof(buf), "%s: %.1f %s", rows[i].name, rows[i].val, rows[i].unit);
        g.setTextColor(COL_TEXT);
        g.drawString(buf, 358, y + 20, 2);
    }

    // Mode & Spare Relay Buttons
    bool sel3 = (selectedRow_ == 3);
    g.fillRoundRect(252, 224, 102, 46, 5, cfg.inputMode == InputSourceMode::BENCH_SIMULATOR ? COL_BLUE : COL_GREEN);
    if (sel3) g.drawRoundRect(252, 224, 102, 46, 5, COL_TEXT);
    g.setTextDatum(MC_DATUM);
    g.setTextColor(COL_TEXT);
    g.drawString(cfg.inputMode == InputSourceMode::BENCH_SIMULATOR ? "SRC: SIM" : "SRC: RS485", 303, 247, 2);

    g.fillRoundRect(362, 224, 102, 46, 5, 0x1E293B);
    g.drawRoundRect(362, 224, 102, 46, 5, COL_BORDER);
    g.drawString("TOGGLE R4", 413, 247, 2);
}

void UiManager::drawSettings(LovyanGFX& g) {
    int pageStart = (selectedRow_ / 6) * 6;
    char valBuf[32]{};

    for (int row = 0; row < 6; ++row) {
        int idx = pageStart + row;
        if (idx >= SETTINGS_COUNT) break;

        int y = 38 + row * 40;
        bool sel = (idx == selectedRow_);
        g.fillRoundRect(8, y, 464, 35, 4, sel ? COL_PANEL_HI : COL_PANEL);
        g.drawRoundRect(8, y, 464, 35, 4, sel ? COL_CYAN : COL_BORDER);

        const char* label = "";
        switch (idx) {
            case 0: label = "Input Mode";
                    snprintf(valBuf, sizeof(valBuf), "%s",
                             editCfg_.inputMode == InputSourceMode::BENCH_SIMULATOR ? "BENCH SIM" : "RS485 MODBUS"); break;
            case 1: label = "Oil Ref Density (15C)";
                    snprintf(valBuf, sizeof(valBuf), "%.1f kg/m3", editCfg_.oilDensityRefKgM3); break;
            case 2: label = "Water Ref Density (15C)";
                    snprintf(valBuf, sizeof(valBuf), "%.1f kg/m3", editCfg_.waterDensityRefKgM3); break;
            case 3: label = "Oil Thermal Expansion";
                    snprintf(valBuf, sizeof(valBuf), "%.5f /C", editCfg_.oilThermalExpPerC); break;
            case 4: label = "HI-WC Alarm Setpoint";
                    snprintf(valBuf, sizeof(valBuf), "%.1f %%", editCfg_.hiWaterCutPct); break;
            case 5: label = "Oil Pulse Volume (R3)";
                    snprintf(valBuf, sizeof(valBuf), "%.2f m3", editCfg_.oilPulseVolumeM3); break;
            case 6: label = "Coriolis Meter Slave ID";
                    snprintf(valBuf, sizeof(valBuf), "ID %u", editCfg_.meterSlaveId); break;
            case 7: label = "Modbus Float Byte Order";
                    snprintf(valBuf, sizeof(valBuf), "%s", floatOrderName(editCfg_.floatOrder)); break;
            case 8: label = "[ACTION] Save Settings"; snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
            case 9: label = "[ACTION] Reset Shift Totals"; snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
            case 10: label = "[ACTION] Reset ALL Totals"; snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
            case 11: label = "[ACTION] Touch Calibration"; snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
        }

        g.setTextDatum(ML_DATUM);
        g.setTextColor(sel ? COL_CYAN : COL_TEXT);
        g.drawString(label, 18, y + 17, 2);

        g.setTextDatum(MR_DATUM);
        g.setTextColor(idx >= 8 ? COL_AMBER : COL_GREEN);
        g.drawString(valBuf, 460, y + 17, 2);
    }
}

void UiManager::drawLogs(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc) {
    char buf[64]{};

    // Hardware Diagnostics Summary
    g.fillRoundRect(8, 36, 464, 64, 6, COL_PANEL);
    g.drawRoundRect(8, 36, 464, 64, 6, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("HARDWARE & BUS DIAGNOSTICS", 16, 42, 2);

    snprintf(buf, sizeof(buf), "FRAM: %s  |  RTC(DS3231): %s  |  4xDAC(TCA): %s",
             proc.framOk ? "OK" : "ERR", proc.rtcOk ? "OK" : "ERR", proc.dacOk ? "OK" : "ERR");
    g.setTextColor((proc.framOk && proc.rtcOk && proc.dacOk) ? COL_GREEN : COL_AMBER);
    g.drawString(buf, 16, 62, 1);

    snprintf(buf, sizeof(buf), "Port1 Master OK:%lu Err:%lu  |  Port2 Slave ID:%u (%lu bps)",
             static_cast<unsigned long>(proc.masterPollOkCount),
             static_cast<unsigned long>(proc.masterPollErrCount),
             cfg.slaveId,
             static_cast<unsigned long>(cfg.slaveBaud));
    g.setTextColor(COL_MUTED);
    g.drawString(buf, 16, 78, 1);

    // Event Log Table
    g.fillRoundRect(8, 106, 464, 176, 6, COL_PANEL);
    g.drawRoundRect(8, 106, 464, 176, 6, COL_BORDER);
    g.setTextColor(COL_CYAN);
    g.drawString("EVENT & FAULT LOG (NEWEST FIRST)", 16, 112, 2);

    EventLogEntry entries[8]{};
    size_t count = g_state.getEvents(entries, 8);
    if (count == 0) {
        g.setTextColor(COL_MUTED);
        g.drawString("No events recorded yet.", 16, 140, 2);
        return;
    }

    char ts[24]{};
    for (size_t i = 0; i < count; ++i) {
        int y = 136 + static_cast<int>(i) * 18;
        RtcManager::formatTimestamp(entries[i].unixTime, ts, sizeof(ts));
        snprintf(buf, sizeof(buf), "%s  |  %-10s  |  WC: %.1f%%  |  Mask: 0x%02X",
                 ts, eventCodeName(entries[i].eventCode), entries[i].waterCutPct, entries[i].faultMask);
        g.setTextColor((entries[i].eventCode == 2 || entries[i].eventCode == 4) ? COL_AMBER : COL_TEXT);
        g.drawString(buf, 16, y, 1);
    }
}

} // namespace noc
