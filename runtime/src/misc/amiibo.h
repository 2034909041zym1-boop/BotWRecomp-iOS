#pragma once
#include <stdint.h>

namespace amiibo {

struct Preset {
    const char* name;
    const char* reward_hint;
    uint8_t char_id[2];   // big-endian gameCharacterId
    uint8_t variation;    // characterVariant
    uint8_t figure_type;  // 0 = figure
    uint16_t model_id;    // modelNumber
    uint8_t series;       // amiibo series (0x09 = Zelda, 0x00 = SSB)
    bool wolf_link_20;    // supply 20-heart TP HD Wolf Link ApplicationArea
};

int count();
const Preset& preset(int idx);
void trigger_scan(int idx);
bool is_scanning();
const char* last_scanned_name();

}  // namespace amiibo
