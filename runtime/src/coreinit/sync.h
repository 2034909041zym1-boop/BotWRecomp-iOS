#pragma once
#include <stdint.h>

namespace coreinit {
void init_event(uint32_t e, int initial, int mode);
void signal_event(uint32_t e);
}  // namespace coreinit
