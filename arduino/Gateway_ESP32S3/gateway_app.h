#pragma once
/**
 * @file gateway_app.h
 * @brief Arduino/PlatformIO shared entrypoint functions for ESP32-S3 Gateway.
 */

namespace mscb {
namespace gateway {

void appSetup();
void appLoop();

} // namespace gateway
} // namespace mscb
