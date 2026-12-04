#include <Arduino.h>
#include "pole_app.h"

void setup() {
    mscb::pole::appSetup();
}

void loop() {
    mscb::pole::appLoop();
}
