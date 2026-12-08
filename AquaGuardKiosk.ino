#include "include/AquaGuardKiosk.h"

AquaGuardKiosk kiosk;

void setup() {
  kiosk.begin();
}

void loop() {
  kiosk.update();
}
