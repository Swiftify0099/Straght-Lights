/**
 * MSCB Smart Pole Phase 1 — Main Gateway (ESP32-S3-WROOM N16R8)
 *
 * Arduino IDE Board Settings:
 *   Board           : ESP32S3 Dev Module
 *   Flash Size      : 16MB (128Mb)
 *   PSRAM           : OPI PSRAM
 *   Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)
 *   Flash Mode      : QIO 80MHz
 *   Upload Speed    : 921600
 *
 * Before uploading, copy `secrets.example.h` -> `secrets.h` in this sketch
 * folder (or in `config/secrets.h` and re-run `tools/sync_arduino_sketches.ps1`).
 */

#include "gateway_app.h"

void setup() {
    mscb::gateway::appSetup();
}

void loop() {
    mscb::gateway::appLoop();
}