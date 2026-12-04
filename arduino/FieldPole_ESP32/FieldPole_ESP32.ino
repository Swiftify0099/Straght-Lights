/**
 * MSCB Smart Pole Phase 1 — Field Pole (ESP32-WROOM-32 DevKit)
 *
 * Arduino IDE Board Settings:
 *   Board           : ESP32 Dev Module
 *   Flash Size      : 4MB (32Mb)
 *   PSRAM           : Disabled
 *   Partition Scheme: Default 4MB with spiffs (1.2MB APP/1.5MB SPIFFS)
 *   Upload Speed    : 921600
 *
 * Production safety lock MSCB_RELAYS_LOCKED_DISABLED=1 is enabled by default
 * in `build_config.h`. Before uploading, copy `secrets.example.h` -> `secrets.h`.
 */

#include "pole_app.h"

void setup() {
    mscb::pole::appSetup();
}

void loop() {
    mscb::pole::appLoop();
}