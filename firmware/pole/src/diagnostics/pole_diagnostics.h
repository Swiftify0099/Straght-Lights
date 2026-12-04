#pragma once
/**
 * @file pole_diagnostics.h
 * @brief Safe Serial diagnostics for Field Pole (never prints cryptographic keys).
 */

#include <stdint.h>

namespace mscb {
namespace pole {

void logPoleBootBanner(uint16_t poleNodeId, uint32_t bootEpoch, bool relaysLocked);

} // namespace pole
} // namespace mscb
