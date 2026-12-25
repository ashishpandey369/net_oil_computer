#pragma once

#include "noc_types.h"
#include "drivers/keypad_leds.h"
#include "lgfx_config.hpp"

namespace noc {

enum class UiScreen : uint8_t {
    DASHBOARD = 0,
    IO_AND_SIM = 1,
    SETTINGS = 2,
    LOGS = 3
};

class UiManager {
public:
    void init(NocConfig& cfg);
    void update(KeyId key, uint32_t nowMs);
    void runTouchCalibration();

private:
    LGFX_NOC lcd_;
    LGFX_Sprite canvas_{&lcd_};
    bool spriteReady_ = false;

    UiScreen screen_ = UiScreen::DASHBOARD;
    int8_t selectedRow_ = 0;
    uint32_t lastDrawMs_ = 0;
    uint32_t lastTouchMs_ = 0;
    bool wasTouched_ = false;
    char toastMsg_[48]{};
    uint32_t toastEndMs_ = 0;

    // Password-protected Settings (#24)
    bool settingsUnlocked_ = false;
    char pinEntry_[5]{};
    uint8_t pinCursor_ = 0;
    uint8_t pinDigitHover_ = 0;

    NocConfig editCfg_{};

    void showToast(const char* msg, uint32_t nowMs);
    void handleKey(KeyId key, uint32_t nowMs);
    void handlePinKey(KeyId key, uint32_t nowMs);
    void handlePinTouch(uint16_t tx, uint16_t ty, uint32_t nowMs);
    void handleTouch(uint16_t tx, uint16_t ty, uint32_t nowMs);
    void adjustSetting(int8_t dir, uint32_t nowMs);
    void executeSettingAction(uint32_t nowMs);

    void render(const NocConfig& cfg, const ProcessData& proc, const TotalizerData& tot, uint32_t nowMs);
    void drawHeader(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc);
    void drawNavBar(LovyanGFX& g);
    void drawDashboard(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc, const TotalizerData& tot);
    void drawIoAndSim(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc);
    void drawPinPrompt(LovyanGFX& g);
    void drawSettings(LovyanGFX& g);
    void drawLogs(LovyanGFX& g, const NocConfig& cfg, const ProcessData& proc);
};

} // namespace noc
