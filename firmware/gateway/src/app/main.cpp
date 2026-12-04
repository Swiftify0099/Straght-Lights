#include <Arduino.h>
#include "gateway_app.h"

void setup() {
    mscb::gateway::appSetup();
}

void loop() {
    mscb::gateway::appLoop();
}
