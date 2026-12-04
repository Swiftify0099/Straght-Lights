#pragma once
/**
 * @file gateway_diagnostics.h
 * @brief Safe Gateway Serial diagnostics (never logs secrets, tokens, or passwords).
 */

#include <stdint.h>

namespace mscb {
namespace gateway {

void logGatewayBootBanner(uint16_t gatewayNodeId, uint32_t bootEpoch, bool psramReady);

} // namespace gateway
} // namespace mscb
