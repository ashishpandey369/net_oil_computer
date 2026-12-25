#include <Arduino.h>
#include <ModbusServerRTU.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>
#include "pins.h"

// =============================================================================
// Coriolis Mass Flowmeter 3-Knob Simulator (Modbus RTU Slave)
// Matches NOC Port 1 Master default settings:
//   Slave ID : 1
//   Baud     : 9600 8N1
//   FC       : 04 (Read Input Registers) and 03 (Read Holding Registers)
//   Registers (IEEE-754 float32 ABCD big-endian, 2 regs each):
//     0..1 : Mixture Mass Flow (kg/h, default) or Vol Flow (m3/h)
//     2..3 : Mixture Density (kg/m3, 750..1050 — <835 tests Entrained Gas alarm)
//     4..5 : Fluid Temperature (C, 5..95)
// =============================================================================

namespace {

constexpr uint8_t  SIM_SLAVE_ID   = 1;
constexpr uint32_t SIM_BAUD_RATE  = 9600;

constexpr float MASS_MIN_KGH      = 0.0f;
constexpr float MASS_MAX_KGH      = 120000.0f;
constexpr float VOL_MIN_M3H       = 0.0f;
constexpr float VOL_MAX_M3H       = 120.0f;
constexpr float DENS_MIN_KGM3     = 750.0f;
constexpr float DENS_MAX_KGM3     = 1050.0f;
constexpr float TEMP_MIN_C        = 5.0f;
constexpr float TEMP_MAX_C        = 95.0f;

constexpr uint16_t REG_COUNT      = 6;

ModbusServerRTU*  g_mbServer  = nullptr;
SemaphoreHandle_t g_regMutex  = nullptr;
uint16_t          g_regs[REG_COUNT]{};

bool  g_massMode       = true; // Default: Coriolis Mass Flow (kg/h)
float g_emaFlow        = 37612.5f;
float g_emaDens        = 885.0f;
float g_emaTemp        = 32.0f;

bool  g_manualOverride = false;
float g_ovrFlow        = 37612.5f;
float g_ovrDens        = 885.0f;
float g_ovrTemp        = 32.0f;

volatile uint32_t g_pollCount  = 0;
volatile uint32_t g_lastPollMs = 0;

char   g_cliBuf[96]{};
size_t g_cliLen = 0;

void writeFloatABCD(uint16_t startReg, float val) {
    if (startReg + 1 >= REG_COUNT) return;
    uint8_t b[4]{};
    memcpy(b, &val, sizeof(float));
    g_regs[startReg]     = (static_cast<uint16_t>(b[3]) << 8) | b[2];
    g_regs[startReg + 1] = (static_cast<uint16_t>(b[1]) << 8) | b[0];
}

float readPotNormalized(int8_t pin) {
    constexpr int SAMPLES = 16;
    uint32_t sum = 0;
    for (int i = 0; i < SAMPLES; ++i) {
        sum += analogRead(pin);
    }
    float norm = static_cast<float>(sum) / (SAMPLES * 4095.0f);
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    return norm;
}

ModbusMessage modbusReadWorker(ModbusMessage request) {
    ModbusMessage response;
    uint16_t addr = 0;
    uint16_t words = 0;
    request.get(2, addr);
    request.get(4, words);

    if (words == 0 || (addr + words) > REG_COUNT) {
        response.setError(request.getServerID(), request.getFunctionCode(), ILLEGAL_DATA_ADDRESS);
        return response;
    }

    response.add(request.getServerID(), request.getFunctionCode(), static_cast<uint8_t>(words * 2));
    if (g_regMutex && xSemaphoreTake(g_regMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        for (uint16_t i = 0; i < words; ++i) {
            response.add(g_regs[addr + i]);
        }
        xSemaphoreGive(g_regMutex);
    } else {
        for (uint16_t i = 0; i < words; ++i) {
            response.add(static_cast<uint16_t>(0));
        }
    }

    g_pollCount++;
    g_lastPollMs = millis();
    return response;
}

void handleCliLine(char* line) {
    while (*line == ' ' || *line == '\t') line++;
    if (*line == '\0') return;

    if (strcmp(line, "help") == 0) {
        Serial.println(F("\n=== Coriolis 3-Knob Simulator CLI ==="));
        Serial.println(F("  status                    - Show current values & poll count"));
        Serial.println(F("  unit mass | vol           - Switch Knob 1 between kg/h and m3/h"));
        Serial.println(F("  set <flow> <dens> <temp>  - Override knob values via Serial"));
        Serial.println(F("  knobs                     - Return to live 3-potentiometer readings"));
    } else if (strcmp(line, "status") == 0) {
        Serial.printf("Mode=%s (%s) | Flow=%.1f %s | Dens=%.1f kg/m3 | Temp=%.1f C | Polls=%lu\n",
                      g_manualOverride ? "OVERRIDE" : "KNOBS",
                      g_massMode ? "MASS" : "VOL",
                      g_emaFlow, g_massMode ? "kg/h" : "m3/h",
                      g_emaDens, g_emaTemp,
                      static_cast<unsigned long>(g_pollCount));
    } else if (strcmp(line, "unit mass") == 0) {
        g_massMode = true;
        Serial.println(F("Knob 1 set to Mass Flow (0..120000 kg/h)."));
    } else if (strcmp(line, "unit vol") == 0) {
        g_massMode = false;
        Serial.println(F("Knob 1 set to Volumetric Flow (0..120 m3/h)."));
    } else if (strcmp(line, "knobs") == 0) {
        g_manualOverride = false;
        Serial.println(F("Switched to live 3-knob ADC mode."));
    } else if (strncmp(line, "set ", 4) == 0) {
        float f = 0, d = 0, t = 0;
        if (sscanf(line + 4, "%f %f %f", &f, &d, &t) == 3) {
            g_ovrFlow = f;
            g_ovrDens = d;
            g_ovrTemp = t;
            g_manualOverride = true;
            Serial.printf("Override active: Flow=%.1f, Dens=%.1f kg/m3, Temp=%.1f C\n", f, d, t);
        } else {
            Serial.println(F("Usage: set <flow> <density_kgm3> <temp_c>"));
        }
    } else {
        Serial.println(F("Unknown command. Type 'help'."));
    }
}

void pollCli() {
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

} // namespace

void setup() {
    Serial.begin(115200);
    delay(250);
    Serial.println(F("\nBooting Coriolis 3-Knob Flowmeter Simulator (ESP32)"));

    pinMode(PIN_STATUS_LED, OUTPUT);
    digitalWrite(PIN_STATUS_LED, LOW);

    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);

    g_regMutex = xSemaphoreCreateMutex();

    RTUutils::prepareHardwareSerial(Serial2);
    Serial2.begin(SIM_BAUD_RATE, SERIAL_8N1, PIN_RS485_RX, PIN_RS485_TX);

    g_mbServer = new ModbusServerRTU(2000, PIN_RS485_DE);
    g_mbServer->registerWorker(SIM_SLAVE_ID, READ_INPUT_REGISTER, &modbusReadWorker);
    g_mbServer->registerWorker(SIM_SLAVE_ID, READ_HOLD_REGISTER, &modbusReadWorker);
    g_mbServer->begin(Serial2, 0);

    Serial.printf("Modbus RTU Slave ready: ID=%u, Baud=%lu 8N1, TX=%d RX=%d\n",
                  SIM_SLAVE_ID, static_cast<unsigned long>(SIM_BAUD_RATE),
                  PIN_RS485_TX, PIN_RS485_RX);
    Serial.println(F("Type 'help' for Serial override commands."));
}

void loop() {
    pollCli();

    if (g_manualOverride) {
        g_emaFlow = g_ovrFlow;
        g_emaDens = g_ovrDens;
        g_emaTemp = g_ovrTemp;
    } else {
        const float fMin = g_massMode ? MASS_MIN_KGH : VOL_MIN_M3H;
        const float fMax = g_massMode ? MASS_MAX_KGH : VOL_MAX_M3H;
        const float rawFlow = fMin + readPotNormalized(PIN_POT_FLOW) * (fMax - fMin);
        const float rawDens = DENS_MIN_KGM3 + readPotNormalized(PIN_POT_DENSITY) * (DENS_MAX_KGM3 - DENS_MIN_KGM3);
        const float rawTemp = TEMP_MIN_C + readPotNormalized(PIN_POT_TEMP) * (TEMP_MAX_C - TEMP_MIN_C);

        constexpr float ALPHA = 0.20f;
        g_emaFlow = g_emaFlow * (1.0f - ALPHA) + rawFlow * ALPHA;
        g_emaDens = g_emaDens * (1.0f - ALPHA) + rawDens * ALPHA;
        g_emaTemp = g_emaTemp * (1.0f - ALPHA) + rawTemp * ALPHA;
    }

    if (g_regMutex && xSemaphoreTake(g_regMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        writeFloatABCD(0, g_emaFlow);
        writeFloatABCD(2, g_emaDens);
        writeFloatABCD(4, g_emaTemp);
        xSemaphoreGive(g_regMutex);
    }

    const bool recentlyPolled = (g_lastPollMs > 0) && ((millis() - g_lastPollMs) < 120);
    digitalWrite(PIN_STATUS_LED, recentlyPolled ? HIGH : LOW);

    delay(50);
}
