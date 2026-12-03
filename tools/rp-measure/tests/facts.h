// The model facts of the unit tests of rp-measure.
#ifndef MEAS_TEST_FACTS_H
#define MEAS_TEST_FACTS_H

#include "rp-cli/board.h"

inline auto facts125() -> rp::cli::board::BoardFacts {
    rp::cli::board::BoardFacts f;
    f.modelId = 2;
    f.modelName = "STEMlab 125-14 v1.1";
    f.adcRateHz = 125000000;
    f.adcChannels = 2;
    f.adcBits = 14;
    f.adcFullScaleV = 1;
    f.adcGainLv = {1, 1, 0, 0};
    f.adcGainHv = {20, 20, 0, 0};
    f.adcLvHv = true;
    f.dacPresent = true;
    f.dacChannels = 2;
    f.dacRateHz = 125000000;
    f.dacOutFullScaleV = {1, 1, 0, 0};
    return f;
}

inline auto facts4in() -> rp::cli::board::BoardFacts {
    auto f = facts125();
    f.modelId = 10;
    f.modelName = "STEMlab 125-14 4-Input v1.3";
    f.adcChannels = 4;
    f.adcGainLv = {1, 1, 1, 1};
    f.adcGainHv = {20, 20, 20, 20};
    f.dacPresent = false;
    f.dacChannels = 0;
    f.dacOutFullScaleV = {0, 0, 0, 0};
    return f;
}

inline auto facts250() -> rp::cli::board::BoardFacts {
    auto f = facts125();
    f.modelId = 13;
    f.modelName = "SIGNALlab 250-12 v1.2";
    f.adcRateHz = 250000000;
    f.adcBits = 12;
    f.adcAcDc = true;
    f.dacRateHz = 250000000;
    return f;
}

#endif  // MEAS_TEST_FACTS_H
