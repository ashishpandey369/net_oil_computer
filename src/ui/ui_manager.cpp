#include "ui_manager.h"
#include "core/system_state.h"
#include "core/config_manager.h"
#include "drivers/rtc_manager.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace noc {

namespace {
constexpr uint32_t COL_BG       = 0x0B121E;
constexpr uint32_t COL_PANEL    = 0x132033;
constexpr uint32_t COL_PANEL_HI = 0x1D304A;
constexpr uint32_t COL_BORDER   = 0x2B4366;
constexpr uint32_t COL_TEXT     = 0xF1F5F9;
constexpr uint32_t COL_MUTED    = 0x8BA3C7;
constexpr uint32_t COL_CYAN     = 0x22D3EE;
constexpr uint32_t COL_GREEN    = 0x22C55E;
constexpr uint32_t COL_AMBER    = 0xF59E0B;
constexpr uint32_t COL_RED      = 0xEF4444;
constexpr uint32_t COL_BLUE     = 0x3B82F6;

constexpr int8_t SETTINGS_COUNT = 16;

const char* varShortName(AnalogOutputVar v) {
    switch (v) {
        case AnalogOutputVar::NET_OIL_FLOW:  return "NET OIL";
        case AnalogOutputVar::WATER_CUT_PCT: return "WATER CUT";
        case AnalogOutputVar::GROSS_FLOW:    return "GROSS CRD";
        case AnalogOutputVar::WATER_FLOW:    return "WATER FLW";
        case AnalogOutputVar::DENSITY:       return "MIX DENS";
        case AnalogOutputVar::TEMPERATURE:   return "TEMP";
        default:                             return "UNK";
    }
}

const char* flowTypeName(FlowInputType t) {
    switch (t) {
        case FlowInputType::MASS_KGH: return "MASS (kg/h)";
        case FlowInputType::MASS_TH:  return "MASS (t/h)";
        case FlowInputType::VOL_M3H:  return "VOL (m3/h)";
        default:                      return "MASS (kg/h)";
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
        case 6: return "GAS/UNREL";
        case 7: return "CFG BACKUP";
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

    canvas_.setPsram(true);
    canvas_.setColorDepth(16);
    spriteReady_ = canvas_.createSprite(480, 320);

    editCfg_ = cfg;
    toastMsg_[0] = '\0';
    settingsUnlocked_ = false;
    memset(pinEntry_, 0, sizeof(pinEntry_));
    pinCursor_ = 0;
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
    if (key != KeyId::NONE) {
        handleKey(key, nowMs);
    }

    uint16_t tx = 0, ty = 0;
    bool touched = lcd_.getTouch(&tx, &ty);
    if (touched && !wasTouched_ && (nowMs - lastTouchMs_) > 160) {
        lastTouchMs_ = nowMs;
        handleTouch(tx, ty, nowMs);
    }
    wasTouched_ = touched;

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

void UiManager::handlePinKey(KeyId key, uint32_t nowMs) {
    if (key == KeyId::UP || key == KeyId::RIGHT) {
        pinDigitHover_ = (pinDigitHover_ + 1) % 10;
    } else if (key == KeyId::DOWN || key == KeyId::LEFT) {
        pinDigitHover_ = (pinDigitHover_ + 9) % 10;
    } else if (key == KeyId::ENTER) {
        if (pinCursor_ < 4) {
            pinEntry_[pinCursor_++] = static_cast<char>('0' + pinDigitHover_);
            pinEntry_[pinCursor_] = '\0';
        }
        if (pinCursor_ == 4) {
            NocConfig cfg{};
            g_state.getConfig(cfg);
            if (static_cast<uint16_t>(atoi(pinEntry_)) == cfg.configPin) {
                settingsUnlocked_ = true;
                g_state.getConfig(editCfg_);
                showToast("Settings Unlocked", nowMs);
            } else {
                showToast("Invalid PIN", nowMs);
            }
            pinCursor_ = 0;
            pinEntry_[0] = '\0';
        }
    }
}

void UiManager::handlePinTouch(uint16_t tx, uint16_t ty, uint32_t nowMs) {
    // 4x3 keypad centered at x=120..360, y=104..268 (btn 56x38, gap 4)
    if (tx < 120 || tx > 360 || ty < 104 || ty > 272) return;
    int col = (tx - 120) / 60;
    int row = (ty - 104) / 42;
    if (col < 0 || col > 3 || row < 0 || row > 3) return;
    // Grid: [1][2][3][DEL], [4][5][6][CLR], [7][8][9][OK], [*][0][#][OK]
    int idx = row * 4 + col;
    static const char* MAP[16] = {
        "1","2","3","<",
        "4","5","6","C",
        "7","8","9","K",
        "0","0","K","K"
    };
    const char ch = MAP[idx][0];
    if (ch == '<') {
        if (pinCursor_ > 0) pinEntry_[--pinCursor_] = '\0';
    } else if (ch == 'C') {
        pinCursor_ = 0;
        pinEntry_[0] = '\0';
    } else if (ch == 'K') {
        NocConfig cfg{};
        g_state.getConfig(cfg);
        if (pinCursor_ == 4 && static_cast<uint16_t>(atoi(pinEntry_)) == cfg.configPin) {
            settingsUnlocked_ = true;
            g_state.getConfig(editCfg_);
            showToast("Settings Unlocked", nowMs);
        } else {
            showToast("Invalid PIN", nowMs);
        }
        pinCursor_ = 0;
        pinEntry_[0] = '\0';
    } else if (pinCursor_ < 4) {
        pinEntry_[pinCursor_++] = ch;
        pinEntry_[pinCursor_] = '\0';
    }
}

void UiManager::handleKey(KeyId key, uint32_t nowMs) {
    if (key == KeyId::MENU) {
        screen_ = static_cast<UiScreen>((static_cast<uint8_t>(screen_) + 1) % 4);
        selectedRow_ = 0;
        if (screen_ != UiScreen::SETTINGS) {
            settingsUnlocked_ = false;
            pinCursor_ = 0;
            pinEntry_[0] = '\0';
        } else {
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
                float step = (cfg.flowInputType == FlowInputType::MASS_KGH) ? 2000.0f : 2.5f;
                float maxV = (cfg.flowInputType == FlowInputType::MASS_KGH) ? 150000.0f : 150.0f;
                cfg.simRawFlow = constrain(cfg.simRawFlow + dir * step, 0.0f, maxV);
            } else if (selectedRow_ == 1) {
                cfg.simDensityKgM3 = constrain(cfg.simDensityKgM3 + dir * 5.0f, 600.0f, 1100.0f);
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
        if (!settingsUnlocked_) {
            handlePinKey(key, nowMs);
            return;
        }
        if (key == KeyId::UP) {
            selectedRow_ = (selectedRow_ + SETTINGS_COUNT - 1) % SETTINGS_COUNT;
        } else if (key == KeyId::DOWN) {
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
    if (ty >= 288) {
        uint8_t tab = tx / 120;
        if (tab > 3) tab = 3;
        screen_ = static_cast<UiScreen>(tab);
        selectedRow_ = 0;
        if (screen_ != UiScreen::SETTINGS) {
            settingsUnlocked_ = false;
            pinCursor_ = 0;
            pinEntry_[0] = '\0';
        } else {
            g_state.getConfig(editCfg_);
        }
        return;
    }

    if (screen_ == UiScreen::IO_AND_SIM) {
        if (tx >= 245 && ty >= 40 && ty <= 280) {
            NocConfig cfg{};
            g_state.getConfig(cfg);
            if (ty >= 75 && ty < 120) {
                float step = (cfg.flowInputType == FlowInputType::MASS_KGH) ? 2000.0f : 2.5f;
                float maxV = (cfg.flowInputType == FlowInputType::MASS_KGH) ? 150000.0f : 150.0f;
                cfg.simRawFlow = constrain(cfg.simRawFlow + ((tx < 360) ? -step : step), 0.0f, maxV);
                g_state.setConfig(cfg);
            } else if (ty >= 122 && ty < 167) {
                cfg.simDensityKgM3 = constrain(cfg.simDensityKgM3 + ((tx < 360) ? -5.0f : 5.0f), 600.0f, 1100.0f);
                g_state.setConfig(cfg);
            } else if (ty >= 169 && ty < 214) {
                cfg.simTempC = constrain(cfg.simTempC + ((tx < 360) ? -1.0f : 1.0f), -10.0f, 120.0f);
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

    if (screen_ == UiScreen::SETTINGS) {
        if (!settingsUnlocked_) {
            handlePinTouch(tx, ty, nowMs);
            return;
        }
        if (ty >= 38 && ty < 284) {
            int8_t pageStart = (selectedRow_ / 6) * 6;
            int8_t clickedOffset = (ty - 40) / 40;
            if (clickedOffset >= 0 && clickedOffset < 6) {
                int8_t idx = pageStart + clickedOffset;
                if (idx < SETTINGS_COUNT) {
                    selectedRow_ = idx;
                    if (tx >= 290 && tx < 380) {
                        adjustSetting(-1, nowMs);
                    } else if (tx >= 380) {
                        if (idx >= 10) executeSettingAction(nowMs);
                        else           adjustSetting(+1, nowMs);
                    } else if (idx >= 10) {
                        executeSettingAction(nowMs);
                    }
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
            editCfg_.flowInputType = static_cast<FlowInputType>((static_cast<uint8_t>(editCfg_.flowInputType) + 3 + dir) % 3);
            break;
        case 2:
            editCfg_.oilDensityRefKgM3 = constrain(editCfg_.oilDensityRefKgM3 + dir * 2.5f, 650.0f, 980.0f);
            break;
        case 3:
            editCfg_.waterDensityRefKgM3 = constrain(editCfg_.waterDensityRefKgM3 + dir * 2.5f, 950.0f, 1150.0f);
            break;
        case 4:
            editCfg_.oilThermalExpPerC = constrain(editCfg_.oilThermalExpPerC + dir * 0.00005f, 0.0001f, 0.0020f);
            break;
        case 5:
            editCfg_.hiWaterCutPct = constrain(editCfg_.hiWaterCutPct + dir * 1.0f, 5.0f, 95.0f);
            break;
        case 6:
            editCfg_.gasDensityTolKgM3 = constrain(editCfg_.gasDensityTolKgM3 + dir * 2.5f, 5.0f, 80.0f);
            break;
        case 7:
            editCfg_.oilPulseVolumeM3 = constrain(editCfg_.oilPulseVolumeM3 + dir * 0.05f, 0.01f, 5.0f);
            break;
        case 8:
            editCfg_.meterSlaveId = static_cast<uint8_t>(constrain(static_cast<int>(editCfg_.meterSlaveId) + dir, 1, 247));
            break;
        case 9:
            editCfg_.floatOrder = static_cast<FloatByteOrder>((static_cast<uint8_t>(editCfg_.floatOrder) + 4 + dir) % 4);
            break;
        default:
            break;
    }
}

void UiManager::executeSettingAction(uint32_t nowMs) {
    switch (selectedRow_) {
        case 10:
            ConfigManager::save(editCfg_);
            g_state.setConfig(editCfg_);
            showToast("Settings Saved to NVS", nowMs);
            break;
        case 11:
            ConfigManager::save(editCfg_);
            g_state.setConfig(editCfg_);
            g_state.requestConfigBackup();
            showToast("Config Backed Up to FRAM", nowMs);
            break;
        case 12:
            g_state.requestConfigRestore();
            showToast("Restoring Config from FRAM", nowMs);
            break;
        case 13:
            g_state.requestResetShiftTotals();
            showToast("Batch/Shift Totals Reset", nowMs);
            break;
        case 14:
            g_state.requestResetAllTotals();
            showToast("All Totals Reset", nowMs);
            break;
        case 15:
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
        case UiScreen::SETTINGS:
            if (settingsUnlocked_) drawSettings(g);
            else                   drawPinPrompt(g);
            break;
        case UiScreen::LOGS:       drawLogs(g, cfg, proc);           break;
    }

    drawNavBar(g);

    if (toastMsg_[0] != '\0' && static_cast<int32_t>(toastEndMs_ - nowMs) > 0) {
        g.fillRoundRect(100, 248, 280, 28, 6, COL_BLUE);
        g.drawRoundRect(100, 248, 280, 28, 6, COL_TEXT);
        g.setTextColor(COL_TEXT);
        g.setTextDatum(MC_DATUM);
        g.drawString(toastMsg_, 240, 262, 2);
    }

    if (spriteReady_) {
        canvas_.pushSprite(0, 0);
    }
}

void UiManager::drawHeader(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc) {
    g.fillRect(0, 0, 480, 28, 0x0F1B2D);
    g.drawFastHLine(0, 28, 480, COL_BORDER);

    g.setTextDatum(ML_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("NOC", 8, 14, 2);

    uint32_t linkCol = COL_BLUE;
    const char* linkTxt = "SIMULATOR";
    if (cfg.inputMode == InputSourceMode::MODBUS_FLOWMETER) {
        linkCol = proc.flowmeterOnline ? COL_GREEN : COL_RED;
        linkTxt = proc.flowmeterOnline ? "METER OK" : "COMM LOSS";
    }
    g.fillRoundRect(48, 4, 88, 20, 4, linkCol);
    g.setTextDatum(MC_DATUM);
    g.setTextColor(COL_BG);
    g.drawString(linkTxt, 92, 14, 1);

    const uint16_t activeAlarms = proc.faultMask & ~FaultBit::SIMULATOR_ACT;
    if (activeAlarms == 0) {
        g.fillRoundRect(142, 4, 128, 20, 4, 0x113624);
        g.drawRoundRect(142, 4, 128, 20, 4, COL_GREEN);
        g.setTextColor(COL_GREEN);
        g.drawString("SYS NORMAL", 206, 14, 1);
    } else {
        g.fillRoundRect(142, 4, 128, 20, 4, COL_RED);
        g.setTextColor(COL_TEXT);
        const char* fStr = (activeAlarms & FaultBit::FLOWMETER_COMM) ? "FAULT: COMM"
                         : (activeAlarms & FaultBit::ENTRAINED_GAS)  ? "ALARM: GAS/UNREL"
                         : (activeAlarms & FaultBit::UNRELIABLE_CALC)? "ALARM: UNRELIABLE"
                         : (activeAlarms & FaultBit::HIGH_WATER_CUT) ? "ALARM: HI-WC"
                                                                     : "FAULT ACTIVE";
        g.drawString(fStr, 206, 14, 1);
    }

    char ts[24]{};
    RtcManager::formatTimestamp(proc.unixTime, ts, sizeof(ts));
    char rightStr[32]{};
    snprintf(rightStr, sizeof(rightStr), "%s | %lus", ts + 11, static_cast<unsigned long>(proc.dataAgeSec));
    g.setTextDatum(MR_DATUM);
    g.setTextColor(COL_TEXT);
    g.drawString(rightStr, 472, 14, 2);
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
    char buf[64]{};

    // --- Row 1 Hero Cards (y=32..106) ---
    g.fillRoundRect(8, 32, 228, 74, 6, COL_PANEL);
    g.drawRoundRect(8, 32, 228, 74, 6, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_MUTED);
    g.drawString("NET OIL FLOW RATE (m3/h)", 16, 37, 1);
    snprintf(buf, sizeof(buf), "%.2f", proc.netOilFlowM3h);
    g.setTextColor(COL_CYAN);
    g.drawString(buf, 16, 53, 6);

    const bool hiWc = (proc.faultMask & FaultBit::HIGH_WATER_CUT) != 0;
    const uint32_t wcCol = hiWc ? COL_RED : (proc.waterCutPct > cfg.hiWaterCutPct * 0.8f ? COL_AMBER : COL_GREEN);
    g.fillRoundRect(244, 32, 228, 74, 6, COL_PANEL);
    g.drawRoundRect(244, 32, 228, 74, 6, hiWc ? COL_RED : COL_BORDER);
    g.setTextColor(COL_MUTED);
    g.drawString("WATER CUT (%)", 252, 37, 1);
    snprintf(buf, sizeof(buf), "%.1f%%", proc.waterCutPct);
    g.setTextColor(wcCol);
    g.drawString(buf, 252, 50, 6);

    g.fillRect(252, 93, 212, 7, 0x0A111C);
    int barW = static_cast<int>((constrain(proc.waterCutPct, 0.0f, 100.0f) / 100.0f) * 212.0f);
    g.fillRect(252, 93, barW, 7, wcCol);
    int tripX = 252 + static_cast<int>((constrain(cfg.hiWaterCutPct, 0.0f, 100.0f) / 100.0f) * 212.0f);
    g.drawFastVLine(tripX, 90, 13, COL_TEXT);

    // --- Row 2: 4 Live Process Metric Cards (y=110..162) ---
    struct Metric { const char* title; const char* unit; float val; const char* fmt; uint32_t col; };
    Metric metrics[4] = {
        {"GROSS CRUDE FLOW", "m3/h",  proc.grossFlowM3h, "%.2f", COL_TEXT},
        {"WATER FLOW",       "m3/h",  proc.waterFlowM3h, "%.2f", COL_BLUE},
        {"MIXTURE DENSITY",  "kg/m3", proc.densityKgM3,  "%.1f", COL_AMBER},
        {"TEMPERATURE",      "deg C", proc.temperatureC, "%.1f", COL_TEXT}
    };
    for (int i = 0; i < 4; ++i) {
        int x = 8 + i * 118;
        g.fillRoundRect(x, 110, 112, 52, 5, COL_PANEL);
        g.drawRoundRect(x, 110, 112, 52, 5, COL_BORDER);
        g.setTextDatum(TL_DATUM);
        g.setTextColor(COL_MUTED);
        g.drawString(metrics[i].title, x + 5, 114, 1);
        snprintf(buf, sizeof(buf), metrics[i].fmt, metrics[i].val);
        g.setTextColor(metrics[i].col);
        g.drawString(buf, x + 5, 127, 4);
        g.setTextColor(COL_MUTED);
        g.drawString(metrics[i].unit, x + 5, 150, 1);
    }

    // --- Row 3: Separate Dry Oil Density & Water Density Cards (#7, #8) (y=166..202) ---
    g.fillRoundRect(8, 166, 228, 36, 5, COL_PANEL);
    g.drawRoundRect(8, 166, 228, 36, 5, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_MUTED);
    g.drawString("DRY OIL DENSITY (kg/m3)", 14, 170, 1);
    snprintf(buf, sizeof(buf), "Ref 15C: %.1f  |  @T: %.1f", cfg.oilDensityRefKgM3, proc.compOilDensityKgM3);
    g.setTextColor(COL_CYAN);
    g.drawString(buf, 14, 183, 1);

    g.fillRoundRect(244, 166, 228, 36, 5, COL_PANEL);
    g.drawRoundRect(244, 166, 228, 36, 5, COL_BORDER);
    g.setTextColor(COL_MUTED);
    g.drawString("WATER DENSITY (kg/m3)", 250, 170, 1);
    snprintf(buf, sizeof(buf), "Ref 15C: %.1f |  @T: %.1f", cfg.waterDensityRefKgM3, proc.compWaterDensityKgM3);
    g.setTextColor(COL_BLUE);
    g.drawString(buf, 250, 183, 1);

    // --- Row 4: FRAM Totalizers (#11, #13, #14) (y=206..253) ---
    g.fillRoundRect(8, 206, 464, 47, 5, COL_PANEL);
    g.drawRoundRect(8, 206, 464, 47, 5, COL_BORDER);

    snprintf(buf, sizeof(buf), "NET OIL TOT: %.2f m3", tot.netOilTotalM3);
    g.setTextColor(COL_CYAN);
    g.drawString(buf, 14, 212, 1);

    snprintf(buf, sizeof(buf), "TOTAL WATER: %.2f m3", tot.waterTotalM3);
    g.setTextColor(COL_BLUE);
    g.drawString(buf, 166, 212, 1);

    snprintf(buf, sizeof(buf), "GROSS CRUDE TOT: %.2f m3", tot.grossTotalM3);
    g.setTextColor(COL_TEXT);
    g.drawString(buf, 314, 212, 1);

    snprintf(buf, sizeof(buf), "SHIFT OIL: %.2f m3 | MASS: %.0f kg/h | PLS: %lu | VCF: %.4f",
             tot.shiftNetOilM3, proc.massFlowKgH,
             static_cast<unsigned long>(tot.oilPulseCount), proc.vcf);
    g.setTextColor(COL_MUTED);
    g.drawString(buf, 14, 232, 1);

    // --- Row 5: 4-20 mA & Relay Mini Strip (y=257..283) ---
    g.fillRoundRect(8, 257, 464, 26, 4, 0x0F1B2D);
    g.drawRoundRect(8, 257, 464, 26, 4, COL_BORDER);
    g.setTextDatum(ML_DATUM);
    for (int i = 0; i < 4; ++i) {
        snprintf(buf, sizeof(buf), "AO%d:%.1fmA", i + 1, proc.dacMilliamps[i]);
        g.setTextColor(proc.dacOk ? COL_GREEN : COL_AMBER);
        g.drawString(buf, 14 + i * 76, 270, 1);
    }
    const char* rNames[4] = {"R1", "R2", "R3", "R4"};
    for (int i = 0; i < 4; ++i) {
        int rx = 328 + i * 35;
        g.fillRoundRect(rx, 261, 30, 18, 3, proc.relayState[i] ? COL_AMBER : 0x1E293B);
        g.setTextDatum(MC_DATUM);
        g.setTextColor(proc.relayState[i] ? COL_BG : COL_MUTED);
        g.drawString(rNames[i], rx + 15, 270, 1);
    }
}

void UiManager::drawIoAndSim(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc) {
    char buf[48]{};

    g.fillRoundRect(8, 34, 230, 248, 6, COL_PANEL);
    g.drawRoundRect(8, 34, 230, 248, 6, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("4-20 mA OUTPUTS (MCP4725)", 16, 40, 2);

    for (int i = 0; i < 4; ++i) {
        int y = 64 + i * 36;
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
    g.drawString("RELAY OUTPUTS", 16, 210, 2);
    const char* rLbl[4] = {"R1:FAULT", "R2:HI-WC", "R3:PULSE", "R4:SPARE"};
    for (int i = 0; i < 4; ++i) {
        int rx = 16 + (i % 2) * 108;
        int ry = 232 + (i / 2) * 22;
        g.fillRoundRect(rx, ry, 102, 18, 3, proc.relayState[i] ? COL_AMBER : 0x1E293B);
        g.setTextDatum(MC_DATUM);
        g.setTextColor(proc.relayState[i] ? COL_BG : COL_MUTED);
        g.drawString(rLbl[i], rx + 51, ry + 9, 1);
    }

    g.fillRoundRect(244, 34, 228, 248, 6, COL_PANEL);
    g.drawRoundRect(244, 34, 228, 248, 6, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("3-KNOB BENCH SIMULATOR", 252, 40, 2);

    const char* flowUnit = (cfg.flowInputType == FlowInputType::MASS_KGH) ? "kg/h"
                         : (cfg.flowInputType == FlowInputType::MASS_TH)  ? "t/h" : "m3/h";
    struct SimRow { const char* name; float val; const char* unit; };
    SimRow rows[3] = {
        {"Flow",    cfg.simRawFlow,     flowUnit},
        {"Density", cfg.simDensityKgM3, "kg/m3"},
        {"Temp",    cfg.simTempC,       "C"}
    };
    for (int i = 0; i < 3; ++i) {
        int y = 72 + i * 48;
        bool sel = (selectedRow_ == i);
        g.fillRoundRect(252, y, 212, 40, 4, sel ? COL_PANEL_HI : 0x0F1B2D);
        g.drawRoundRect(252, y, 212, 40, 4, sel ? COL_CYAN : COL_BORDER);

        g.setTextDatum(MC_DATUM);
        g.setTextColor(COL_AMBER);
        g.drawString("-", 270, y + 20, 4);
        g.drawString("+", 446, y + 20, 4);

        snprintf(buf, sizeof(buf), (i == 0 && cfg.flowInputType == FlowInputType::MASS_KGH)
                                     ? "%s: %.0f %s" : "%s: %.1f %s",
                 rows[i].name, rows[i].val, rows[i].unit);
        g.setTextColor(COL_TEXT);
        g.drawString(buf, 358, y + 20, 2);
    }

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

void UiManager::drawPinPrompt(LovyanGFX& g) {
    g.fillRoundRect(60, 36, 360, 244, 8, COL_PANEL);
    g.drawRoundRect(60, 36, 360, 244, 8, COL_BORDER);
    g.setTextDatum(MC_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("SETTINGS LOCKED - ENTER 4-DIGIT PIN", 240, 54, 2);

    char maskBuf[16]{};
    snprintf(maskBuf, sizeof(maskBuf), "%c %c %c %c  [%u]",
             pinCursor_ > 0 ? '*' : '_',
             pinCursor_ > 1 ? '*' : '_',
             pinCursor_ > 2 ? '*' : '_',
             pinCursor_ > 3 ? '*' : '_',
             pinDigitHover_);
    g.fillRoundRect(120, 68, 240, 28, 4, 0x0A111C);
    g.drawRoundRect(120, 68, 240, 28, 4, COL_CYAN);
    g.setTextColor(COL_TEXT);
    g.drawString(maskBuf, 240, 82, 2);

    static const char* LABELS[16] = {
        "1","2","3","DEL",
        "4","5","6","CLR",
        "7","8","9","OK",
        "0","0","OK","OK"
    };
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            int x = 120 + c * 60;
            int y = 104 + r * 42;
            const char* lbl = LABELS[r * 4 + c];
            uint32_t bg = (strcmp(lbl, "OK") == 0) ? COL_GREEN : 0x1E293B;
            g.fillRoundRect(x, y, 56, 38, 4, bg);
            g.drawRoundRect(x, y, 56, 38, 4, COL_BORDER);
            g.setTextColor(strcmp(lbl, "OK") == 0 ? COL_BG : COL_TEXT);
            g.drawString(lbl, x + 28, y + 19, 2);
        }
    }
}

void UiManager::drawSettings(LovyanGFX& g) {
    int pageStart = (selectedRow_ / 6) * 6;
    char valBuf[32]{};

    for (int row = 0; row < 6; ++row) {
        int idx = pageStart + row;
        if (idx >= SETTINGS_COUNT) break;

        int y = 36 + row * 40;
        bool sel = (idx == selectedRow_);
        g.fillRoundRect(8, y, 464, 35, 4, sel ? COL_PANEL_HI : COL_PANEL);
        g.drawRoundRect(8, y, 464, 35, 4, sel ? COL_CYAN : COL_BORDER);

        const char* label = "";
        switch (idx) {
            case 0: label = "Input Mode";
                    snprintf(valBuf, sizeof(valBuf), "%s",
                             editCfg_.inputMode == InputSourceMode::BENCH_SIMULATOR ? "BENCH SIM" : "RS485 MODBUS"); break;
            case 1: label = "Flowmeter Input Type";
                    snprintf(valBuf, sizeof(valBuf), "%s", flowTypeName(editCfg_.flowInputType)); break;
            case 2: label = "Dry Oil Density (15C)";
                    snprintf(valBuf, sizeof(valBuf), "%.1f kg/m3", editCfg_.oilDensityRefKgM3); break;
            case 3: label = "Water Density (15C)";
                    snprintf(valBuf, sizeof(valBuf), "%.1f kg/m3", editCfg_.waterDensityRefKgM3); break;
            case 4: label = "Oil Thermal Expansion";
                    snprintf(valBuf, sizeof(valBuf), "%.5f /C", editCfg_.oilThermalExpPerC); break;
            case 5: label = "HI-WC Alarm Setpoint";
                    snprintf(valBuf, sizeof(valBuf), "%.1f %%", editCfg_.hiWaterCutPct); break;
            case 6: label = "Gas Detect Margin";
                    snprintf(valBuf, sizeof(valBuf), "%.1f kg/m3", editCfg_.gasDensityTolKgM3); break;
            case 7: label = "Oil Pulse Volume (R3)";
                    snprintf(valBuf, sizeof(valBuf), "%.2f m3", editCfg_.oilPulseVolumeM3); break;
            case 8: label = "Coriolis Meter Slave ID";
                    snprintf(valBuf, sizeof(valBuf), "ID %u", editCfg_.meterSlaveId); break;
            case 9: label = "Modbus Float Byte Order";
                    snprintf(valBuf, sizeof(valBuf), "%s", floatOrderName(editCfg_.floatOrder)); break;
            case 10: label = "[ACTION] Save Settings";      snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
            case 11: label = "[ACTION] Backup Cfg to FRAM"; snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
            case 12: label = "[ACTION] Restore Cfg FRAM";   snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
            case 13: label = "[ACTION] Reset Batch/Shift";  snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
            case 14: label = "[ACTION] Reset ALL Totals";   snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
            case 15: label = "[ACTION] Touch Calibration";  snprintf(valBuf, sizeof(valBuf), "ENTER / TAP"); break;
        }

        g.setTextDatum(ML_DATUM);
        g.setTextColor(sel ? COL_CYAN : COL_TEXT);
        g.drawString(label, 18, y + 17, 2);

        g.setTextDatum(MR_DATUM);
        g.setTextColor(idx >= 10 ? COL_AMBER : COL_GREEN);
        g.drawString(valBuf, 460, y + 17, 2);
    }
}

void UiManager::drawLogs(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc) {
    char buf[72]{};

    g.fillRoundRect(8, 34, 464, 66, 6, COL_PANEL);
    g.drawRoundRect(8, 34, 464, 66, 6, COL_BORDER);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_CYAN);
    g.drawString("HARDWARE & BUS DIAGNOSTICS", 16, 40, 2);

    snprintf(buf, sizeof(buf), "FRAM:%s | CfgBkup:%s | RTC:%s | 4xDAC:%s",
             proc.framOk ? "OK" : "ERR",
             proc.framCfgBackupOk ? "OK" : "NONE",
             proc.rtcOk ? "OK" : "ERR",
             proc.dacOk ? "OK" : "ERR");
    g.setTextColor((proc.framOk && proc.rtcOk && proc.dacOk) ? COL_GREEN : COL_AMBER);
    g.drawString(buf, 16, 60, 1);

    snprintf(buf, sizeof(buf), "Port1 Master OK:%lu Err:%lu | Port2 Slave ID:%u (%lu bps)",
             static_cast<unsigned long>(proc.masterPollOkCount),
             static_cast<unsigned long>(proc.masterPollErrCount),
             cfg.slaveId,
             static_cast<unsigned long>(cfg.slaveBaud));
    g.setTextColor(COL_MUTED);
    g.drawString(buf, 16, 78, 1);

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
        snprintf(buf, sizeof(buf), "%s | %-10s | WC:%5.1f%% | 0x%03X",
                 ts, eventCodeName(entries[i].eventCode), entries[i].waterCutPct, entries[i].faultMask);
        const bool warn = (entries[i].eventCode == 2 || entries[i].eventCode == 4 || entries[i].eventCode == 6);
        g.setTextColor(warn ? COL_AMBER : COL_TEXT);
        g.drawString(buf, 16, y, 1);
    }
}

} // namespace noc
