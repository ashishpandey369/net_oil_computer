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

    // 1. Temperature-compensated pure component densities at flowing temperature T:
    //    rho(T) = rho_ref * (1 - alpha * (T - T_ref))
    //    Fallback linearly if alpha is small; clamp to safe physical bounds.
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

    // 3. Range diagnostics on temperature & density
    if (proc.temperatureC < -40.0f || proc.temperatureC > 200.0f || isnan(proc.temperatureC)) {
        proc.faultMask |= FaultBit::TEMP_RANGE;
    } else {
        proc.faultMask &= ~FaultBit::TEMP_RANGE;
    }

    const float denom = rhoWaterT - rhoOilT;
    if (denom <= 5.0f || proc.densityKgM3 < (rhoOilT - 100.0f) ||
        proc.densityKgM3 > (rhoWaterT + 100.0f) || isnan(proc.densityKgM3)) {
        proc.faultMask |= FaultBit::DENSITY_RANGE;
    } else {
        proc.faultMask &= ~FaultBit::DENSITY_RANGE;
    }

    // 4. Water Cut (%) by volume
    float wcPct = 0.0f;
    if (denom > 5.0f && !isnan(proc.densityKgM3)) {
        const float wcFrac = clampf((proc.densityKgM3 - rhoOilT) / denom, 0.0f, 1.0f);
        wcPct = wcFrac * 100.0f;
    }
    proc.waterCutPct = wcPct;

    // 5. Low-flow cutoff & Net Oil / Water split
    float gross = (isnan(proc.grossFlowM3h) || proc.grossFlowM3h < 0.0f) ? 0.0f : proc.grossFlowM3h;
    if (gross < cfg.lowFlowCutoffM3h) {
        gross = 0.0f;
    }

    const float wcFrac = wcPct / 100.0f;
    float netOil = gross * (1.0f - wcFrac);
    if (cfg.applyVcfShrinkage) {
        netOil *= proc.vcf;
    }
    const float waterFlow = gross * wcFrac;

    proc.grossFlowM3h = gross;
    proc.netOilFlowM3h = netOil;
    proc.waterFlowM3h = waterFlow;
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
