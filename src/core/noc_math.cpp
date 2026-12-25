#include "noc_math.h"
#include <math.h>

namespace noc {

namespace {
float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}
} // namespace

void NocMath::computeProcess(const NocConfig& cfg, ProcessData& proc) {
    const float dT = proc.temperatureC - cfg.refTempC;

    // 1. Temperature-compensated Dry Oil Density and Water Density at flowing T
    float rhoOilT = cfg.oilDensityRefKgM3 * (1.0f - cfg.oilThermalExpPerC * dT);
    float rhoWaterT = cfg.waterDensityRefKgM3 * (1.0f - cfg.waterThermalExpPerC * dT);

    rhoOilT = clampf(rhoOilT, 500.0f, 1100.0f);
    rhoWaterT = clampf(rhoWaterT, 850.0f, 1250.0f);

    proc.compOilDensityKgM3 = rhoOilT;
    proc.compWaterDensityKgM3 = rhoWaterT;

    // 2. Volume Correction Factor (API Ch. 11.1 simplified exponential form)
    const float alpha = cfg.oilThermalExpPerC;
    const float vcf = expf(-alpha * dT * (1.0f + 0.8f * alpha * dT));
    proc.vcf = clampf(vcf, 0.70f, 1.25f);

    // 3. Temperature & Density Diagnostics + Entrained/Free Gas Detection (#25)
    bool tempBad = (!isfinite(proc.temperatureC) || proc.temperatureC < -40.0f || proc.temperatureC > 200.0f);
    if (tempBad) proc.faultMask |= FaultBit::TEMP_RANGE;
    else         proc.faultMask &= ~FaultBit::TEMP_RANGE;

    const float denom = rhoWaterT - rhoOilT;
    bool densBad = (denom <= 5.0f || !isfinite(proc.densityKgM3) ||
                    proc.densityKgM3 < 200.0f || proc.densityKgM3 > (rhoWaterT + 150.0f));
    if (densBad) proc.faultMask |= FaultBit::DENSITY_RANGE;
    else         proc.faultMask &= ~FaultBit::DENSITY_RANGE;

    // Entrained / Free Gas causes measured Coriolis mixture density to drop below Dry Oil Density
    const float gasTol = (cfg.gasDensityTolKgM3 > 1.0f) ? cfg.gasDensityTolKgM3 : 15.0f;
    const bool rawFlowActive = isfinite(proc.rawMeterFlow) && (proc.rawMeterFlow > 0.05f);
    const bool entrainedGas = isfinite(proc.densityKgM3) && rawFlowActive &&
                              (proc.densityKgM3 < (rhoOilT - gasTol));
    if (entrainedGas) proc.faultMask |= FaultBit::ENTRAINED_GAS;
    else              proc.faultMask &= ~FaultBit::ENTRAINED_GAS;

    // 4. Convert Coriolis Mass Flow -> Volumetric Gross Crude Flow Rate (#4)
    float raw = (!isfinite(proc.rawMeterFlow) || proc.rawMeterFlow < 0.0f) ? 0.0f : proc.rawMeterFlow;
    float grossM3h = 0.0f;
    float massKgH = 0.0f;
    const float effDens = (isfinite(proc.densityKgM3) && proc.densityKgM3 > 100.0f) ? proc.densityKgM3 : rhoOilT;

    switch (cfg.flowInputType) {
        case FlowInputType::MASS_KGH:
            massKgH = raw;
            grossM3h = massKgH / effDens;
            break;
        case FlowInputType::MASS_TH:
            massKgH = raw * 1000.0f;
            grossM3h = massKgH / effDens;
            break;
        case FlowInputType::VOL_M3H:
        default:
            grossM3h = raw;
            massKgH = grossM3h * effDens;
            break;
    }

    if (grossM3h < cfg.lowFlowCutoffM3h) {
        grossM3h = 0.0f;
        massKgH = 0.0f;
    }

    // 5. Water Cut (%) by volume & Net Oil / Water split
    float wcPct = 0.0f;
    if (denom > 5.0f && isfinite(proc.densityKgM3)) {
        const float wcFrac = clampf((proc.densityKgM3 - rhoOilT) / denom, 0.0f, 1.0f);
        wcPct = wcFrac * 100.0f;
    }
    proc.waterCutPct = wcPct;

    const float wcFrac = wcPct / 100.0f;
    float netOil = grossM3h * (1.0f - wcFrac);
    if (cfg.applyVcfShrinkage) {
        netOil *= proc.vcf;
    }
    const float waterFlow = grossM3h * wcFrac;

    proc.massFlowKgH = massKgH;
    proc.grossFlowM3h = grossM3h;
    proc.netOilFlowM3h = netOil;
    proc.waterFlowM3h = waterFlow;

    // 6. Unreliable Computation summary flag (#25)
    const bool unreliable = (proc.faultMask & (FaultBit::FLOWMETER_COMM |
                                               FaultBit::DENSITY_RANGE |
                                               FaultBit::TEMP_RANGE |
                                               FaultBit::ENTRAINED_GAS)) != 0;
    if (unreliable) proc.faultMask |= FaultBit::UNRELIABLE_CALC;
    else            proc.faultMask &= ~FaultBit::UNRELIABLE_CALC;
}

void NocMath::integrateTotalizers(double deltaSec,
                                  const ProcessData& proc,
                                  TotalizerData& tot,
                                  double& pulseVolumeAccumM3) {
    if (deltaSec <= 0.0 || deltaSec > 10.0) {
        return;
    }
    const double deltaHours = deltaSec / 3600.0;
    const double dGross = static_cast<double>(proc.grossFlowM3h) * deltaHours;
    const double dOil   = static_cast<double>(proc.netOilFlowM3h) * deltaHours;
    const double dWater = static_cast<double>(proc.waterFlowM3h) * deltaHours;

    tot.grossTotalM3  += dGross;
    tot.netOilTotalM3 += dOil;
    tot.waterTotalM3  += dWater;
    tot.shiftNetOilM3 += dOil;
    tot.shiftWaterM3  += dWater;

    pulseVolumeAccumM3 += dOil;
}

} // namespace noc
