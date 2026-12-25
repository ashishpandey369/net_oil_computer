#pragma once

#include "noc_types.h"

namespace noc {

class NocMath {
public:
    // Computes temperature-compensated densities, Water Cut (%), Net Oil Flow,
    // Water Flow, VCF, and range fault flags from grossFlow, density, temperature.
    static void computeProcess(const NocConfig& cfg, ProcessData& proc);

    // Integrates volumetric flow over elapsed deltaSec into totalizers.
    // Returns newly accumulated oil volume since last pulse threshold check (via accumulator).
    static void integrateTotalizers(double deltaSec,
                                    const ProcessData& proc,
                                    TotalizerData& tot,
                                    double& pulseVolumeAccumM3);
};

} // namespace noc
