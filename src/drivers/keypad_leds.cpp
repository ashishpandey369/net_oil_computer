#include "keypad_leds.h"
#include "pins.h"
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>

namespace noc {

namespace {
constexpr int8_t KEY_PINS[6] = {
    PIN_BTN_MENU,
    PIN_BTN_UP,
    PIN_BTN_DOWN,
    PIN_BTN_LEFT,
    PIN_BTN_RIGHT,
    PIN_BTN_ENTER
};

constexpr KeyId KEY_MAP[6] = {
    KeyId::MENU,
    KeyId::UP,
    KeyId::DOWN,
    KeyId::LEFT,
    KeyId::RIGHT,
    KeyId::ENTER
};

Adafruit_NeoPixel rgbLed(1, PIN_LED_RGB, NEO_GRB + NEO_KHZ800);
} // namespace

void KeypadLeds::init() {
    for (uint8_t i = 0; i < NUM_KEYS; ++i) {
        pinMode(KEY_PINS[i], INPUT_PULLUP);
    }
    pinMode(PIN_LED_COMM_OK, OUTPUT);
    pinMode(PIN_LED_ALARM, OUTPUT);
    digitalWrite(PIN_LED_COMM_OK, LOW);
    digitalWrite(PIN_LED_ALARM, LOW);

    rgbLed.begin();
    rgbLed.setBrightness(24);
    rgbLed.setPixelColor(0, rgbLed.Color(0, 40, 80));
    rgbLed.show();
}

KeyId KeypadLeds::pollKey(uint32_t nowMs) {
    constexpr uint32_t DEBOUNCE_MS = 30;
    constexpr uint32_t REPEAT_DELAY_MS = 450;
    constexpr uint32_t REPEAT_RATE_MS = 140;

    KeyId triggered = KeyId::NONE;

    for (uint8_t i = 0; i < NUM_KEYS; ++i) {
        uint8_t raw = static_cast<uint8_t>(digitalRead(KEY_PINS[i]));
        if (raw != lastRaw_[i]) {
            lastRaw_[i] = raw;
            lastChangeMs_[i] = nowMs;
        }
        if ((nowMs - lastChangeMs_[i]) >= DEBOUNCE_MS) {
            if (raw != stable_[i]) {
                stable_[i] = raw;
                if (raw == LOW) {
                    pressStartMs_[i] = nowMs;
                    lastRepeatMs_[i] = nowMs;
                    triggered = KEY_MAP[i];
                }
            } else if (raw == LOW && (KEY_MAP[i] == KeyId::UP || KEY_MAP[i] == KeyId::DOWN ||
                                       KEY_MAP[i] == KeyId::LEFT || KEY_MAP[i] == KeyId::RIGHT)) {
                if ((nowMs - pressStartMs_[i]) >= REPEAT_DELAY_MS &&
                    (nowMs - lastRepeatMs_[i]) >= REPEAT_RATE_MS) {
                    lastRepeatMs_[i] = nowMs;
                    triggered = KEY_MAP[i];
                }
            }
        }
    }

    return triggered;
}

void KeypadLeds::updateStatusLeds(bool commOk, bool faultActive, bool simMode, uint32_t nowMs) {
    digitalWrite(PIN_LED_COMM_OK, (commOk || simMode) ? HIGH : LOW);
    digitalWrite(PIN_LED_ALARM, faultActive ? HIGH : LOW);

    if ((nowMs - lastLedUpdateMs_) < 250) {
        return;
    }
    lastLedUpdateMs_ = nowMs;

    const bool blink = ((nowMs / 500) % 2) == 0;
    if (faultActive) {
        rgbLed.setPixelColor(0, blink ? rgbLed.Color(255, 0, 0) : rgbLed.Color(40, 0, 0));
    } else if (simMode) {
        rgbLed.setPixelColor(0, blink ? rgbLed.Color(0, 140, 255) : rgbLed.Color(0, 50, 120));
    } else if (commOk) {
        rgbLed.setPixelColor(0, rgbLed.Color(0, 200, 60));
    } else {
        rgbLed.setPixelColor(0, blink ? rgbLed.Color(255, 160, 0) : rgbLed.Color(0, 0, 0));
    }
    rgbLed.show();
}

} // namespace noc
