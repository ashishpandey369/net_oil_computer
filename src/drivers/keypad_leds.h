#pragma once

#include <stdint.h>

namespace noc {

enum class KeyId : uint8_t {
    NONE = 0,
    MENU,
    UP,
    DOWN,
    LEFT,
    RIGHT,
    ENTER
};

class KeypadLeds {
public:
    void init();

    // Polls debounced buttons (call at ~20-50 Hz). Returns single press/repeat KeyId.
    KeyId pollKey(uint32_t nowMs);

    // Updates front-panel discrete LEDs + DevKitC-1 onboard RGB status LED
    void updateStatusLeds(bool commOk, bool faultActive, bool simMode, uint32_t nowMs);

private:
    static constexpr uint8_t NUM_KEYS = 6;
    uint8_t lastRaw_[NUM_KEYS] = {1, 1, 1, 1, 1, 1};
    uint8_t stable_[NUM_KEYS] = {1, 1, 1, 1, 1, 1};
    uint32_t lastChangeMs_[NUM_KEYS] = {0};
    uint32_t pressStartMs_[NUM_KEYS] = {0};
    uint32_t lastRepeatMs_[NUM_KEYS] = {0};
    uint32_t lastLedUpdateMs_ = 0;
};

} // namespace noc
