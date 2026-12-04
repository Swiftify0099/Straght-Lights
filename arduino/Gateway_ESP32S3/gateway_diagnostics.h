#pragma once
/**
 * @file gateway_diagnostics.h
 * @brief Safe Gateway Serial diagnostics (never logs secrets, tokens, or passwords).
 */

#include <stdint.h>

namespace mscb {
namespace gateway {

using DiagnosticsSink = void (*)(const char* tag, const char* event, const char* detail, void* ctx);

void logGatewayBootBanner(uint16_t gatewayNodeId, uint32_t bootEpoch, bool psramReady);
void logGatewayEvent(const char* tag, const char* event, const char* detail = nullptr);
void setDiagnosticsSink(DiagnosticsSink sink, void* ctx);

} // namespace gateway
} // namespace mscb
