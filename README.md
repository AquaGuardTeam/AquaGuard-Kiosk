# AquaGuard Kiosk

## What this system is about

AquaGuard Kiosk is the ESP32-based water dispensing interface for the AquaGuard water-station monitoring system. It is designed for Saint Benedict Hall on the OLFU Valenzuela campus and lets CCS students use the station's Cold and Room Temperature water options.

The kiosk combines post-filtration pH, TDS, and turbidity readings with dispensing activity, maintenance state, filter service information, and system alerts. It serves the public interface directly from the ESP32 and applies safety interlocks before dispensing begins.

Sensor values are useful operating indicators; they do not certify that water is microbiologically safe to drink.

## Who we are

We are third-year Bachelor of Science in Information Technology (BSIT) students from the College of Computer Studies (CCS) at Our Lady of Fatima University (OLFU). AquaGuard is our academic technical research project for the SIAA course. We designed the kiosk for Saint Benedict Hall, with CCS students as the intended users of the water station.

## Project documentation

For the technology stack, project structure, ESP32 setup, hardware configuration, offline behavior, safety interlocks, API routes, and deployment instructions, see the [AquaGuard Kiosk technical documentation](docs/technical-documentation.md).