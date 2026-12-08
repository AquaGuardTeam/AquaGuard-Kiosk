#include "include/AquaGuardKiosk.h"

// Keep one kiosk instance alive for the lifetime of the device.
AquaGuardKiosk kiosk;

// Initialize sensors, storage, networking, and the kiosk web server.
void setup() {
  kiosk.begin();
}

// Run the kiosk's non-blocking services continuously.
void loop() {
  kiosk.update();
}
