// VIGO NDIR gas detection demo: web application back end.
// Stage 1: skeleton. Reports the board model to the page; no acquisition yet.

#include <cstdio>
#include <string>

#include "main.h"
#include "rp_hw-profiles.h"
#include "version.h"
#include "web/rp_client.h"

namespace {

// Board model name for the status line, e.g. "STEMlab 125-14 v1.1".
CStringParameter board_name("BOARD_NAME", CBaseParameter::RO, "", 0);

std::string readBoardName() {
    char* name = nullptr;
    if (rp_HPGetModelName(&name) != RP_HP_OK || name == nullptr) {
        return "unknown board";
    }
    return name;
}

}  // namespace

const char* rp_app_desc(void) {
    return "Red Pitaya VIGO NDIR gas detection demo.\n";
}

int rp_app_init(void) {
    fprintf(stderr, "Loading vigo_ndir %s-%s.\n", VERSION_STR, REVISION_STR);
    CDataManager::GetInstance()->SetParamInterval(50);
    CDataManager::GetInstance()->SetSignalInterval(50);
    board_name.Value() = readBoardName();
    // Client status server (port 9091): the page hides its loader once it connects.
    rp_WC_Init();
    return 0;
}

int rp_app_exit(void) {
    fprintf(stderr, "Unloading vigo_ndir %s-%s.\n", VERSION_STR, REVISION_STR);
    return 0;
}

void UpdateParams(void) {}

void OnNewParams(void) {}

void UpdateSignals(void) {}

void UpdateBinarySignals(void) {}

void PostUpdateSignals(void) {}

void PostUpdateBinarySignals(void) {}

void OnNewSignals(void) {}
