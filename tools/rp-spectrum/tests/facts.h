// Board facts of the unit tests (as the board profile would give them).

#ifndef SPECTRUM_TEST_FACTS_H
#define SPECTRUM_TEST_FACTS_H

#include "rp-cli/board.h"

namespace spectest {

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
    f.spectrumMaxHz = 62500000;
    return f;
}

inline auto facts65() -> rp::cli::board::BoardFacts {
    auto f = facts125();
    f.modelId = 30;
    f.modelName = "STEMlab 65-16 TI v1.3";
    f.adcRateHz = 62500000;
    f.adcBits = 16;
    f.adcLvHv = false;
    f.spectrumMaxHz = 31250000;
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
    return f;
}

inline auto facts250() -> rp::cli::board::BoardFacts {
    auto f = facts125();
    f.modelId = 13;
    f.modelName = "SIGNALlab 250-12 v1.2";
    f.adcRateHz = 250000000;
    f.adcBits = 12;
    f.adcAcDc = true;
    return f;
}

}  // namespace spectest

#endif
