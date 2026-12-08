# AquaGuard Kiosk Technical Documentation

## Overview

AquaGuard Kiosk is an ESP32 firmware and local web interface for water dispensing. The ESP32 serves the kiosk directly from LittleFS, samples sensor values, controls a valve output, and communicates with the AquaGuard dashboard backend over HTTPS.

The kiosk can continue dispensing from local sensor readings while the backend is unavailable. It queues sensor readings and completed dispensing sessions in LittleFS for later upload.

## Technology Stack

- ESP32 Arduino firmware
- Arduino IDE or a compatible Arduino build workflow
- ESP32 Wi-Fi and HTTP Secure libraries
- LittleFS flash storage
- ArduinoJson
- HTML, CSS, and JavaScript kiosk interface
- HTTPS AquaGuard dashboard API

## Project Structure

- `AquaGuardKiosk.ino` - Arduino entry point.
- `include/AquaGuardKiosk.h` - Application class and runtime state declarations.
- `include/KioskConfig.h` - Firmware constants and API route configuration.
- `src/AquaGuardKiosk.cpp` - Startup, sensor sampling, safety checks, and main loop.
- `src/KioskWebServer.cpp` - Local kiosk page, local API, and staff valve commands.
- `src/KioskTelemetry.cpp` - Sensor and dispensing telemetry queues and uploads.
- `src/KioskStateStore.cpp` - Cached kiosk state persistence and recovery.
- `hardware_config.h` - Wi-Fi, API, device token, CA certificate, and hardware pin settings.
- `data/kiosk/index.html` - Kiosk page markup.
- `data/kiosk/kiosk.css` - Kiosk page styles.
- `data/kiosk/kiosk.js` - Kiosk page behavior and local API calls.

## Hardware Configuration

Replace the placeholders in `hardware_config.h` before building:

- `AQUAGUARD_WIFI_SSID` - Local Wi-Fi network name.
- `AQUAGUARD_WIFI_PASSWORD` - Local Wi-Fi password.
- `AQUAGUARD_API_HOST` - HTTPS origin of the AquaGuard dashboard. Do not include an API path or trailing slash.
- `AQUAGUARD_CA_CERT` - PEM CA certificate that validates the API HTTPS host.
- `AQUAGUARD_DEVICE_TOKEN` - Token that must match the dashboard's `DEVICE_API_TOKEN`.
- Sensor pins and valve control pin for the selected ESP32 board.
- Sensor sampling interval and warning/critical thresholds.

The firmware uses GPIO26 as the valve control output. Verify the relay or driver, valve, power supply, and fail-closed behavior against their datasheets before field use. Never connect a 12 V load directly to an ESP32 GPIO.

## Setup

1. Install the ESP32 Arduino board support package.
2. Configure `hardware_config.h` with the local Wi-Fi network and AquaGuard API settings.
3. Set `AQUAGUARD_CA_CERT` to a valid PEM CA certificate. HTTPS uploads remain disabled while the host, token, or certificate is invalid or unconfigured.
4. Configure the matching `DEVICE_API_TOKEN` on the AquaGuard dashboard backend.
5. Select the ESP32 board and serial port in Arduino IDE.
6. Upload `data/` to the ESP32 LittleFS partition using the filesystem upload tool that matches the installed ESP32 core.
7. Open `AquaGuardKiosk.ino` and upload the firmware.
8. Open Serial Monitor at 115200 baud to find the assigned kiosk IP address.
9. Connect a phone or kiosk display to the configured Wi-Fi network and open `http://<esp32-ip>/kiosk/`.

## Local Kiosk API

- `GET /api/status` returns the latest readings, operating condition, valve state, maintenance state, dispensing state, and cached station information.
- `POST /api/dispense` starts a timed dispensing session.
- `POST /api/stop` closes the valve immediately.
- `GET /api/device/valve-command` retrieves the latest staff valve command.
- `POST /api/device/valve-command/<id>/acknowledge` reports that a staff valve command was applied or rejected.

A dispense request accepts `mode` set to `cold` or `room_temperature`, and `duration_seconds` set to `3`, `8`, or `12`.

## Dispensing Presets

- Cup: 3 seconds
- Bottle: 8 seconds
- Tumbler: 12 seconds

The ESP32 closes the valve when the selected duration ends. It also closes the valve when readings become stale or critical. The browser countdown is informational and cannot keep a dispensing valve open beyond the firmware timeout.

## Safety Interlocks

- Dispensing requires fresh sensor readings.
- Dispensing is blocked by maintenance mode or an existing remote valve state.
- A raw TDS reading of at least 100 ppm or turbidity of at least 10 NTU is critical.
- A five-sample average of at least 100 ppm TDS or 10 NTU turbidity is critical.
- The default warning thresholds are 50 ppm TDS and 5 NTU turbidity.
- Warning may also be caused by an increase of at least 5 ppm TDS or 1 NTU turbidity across the five-sample window.
- pH is displayed but is not part of the current dispense-blocking or condition thresholds.

Always calibrate sensors against approved reference instruments before field use. Sensor readings are operating indicators and do not certify that water is microbiologically safe to drink.

## Telemetry and Offline Operation

The ESP32 stores timestamped sensor readings and completed dispensing sessions in LittleFS queues. Each queued record has a stable source ID so the dashboard can deduplicate retries when a network response is lost.

- Readings are sent in batches of up to 20 every few seconds when the backend is reachable.
- The reading queue has an 8 MiB software ceiling and is also limited by the LittleFS partition.
- Existing queued records are not overwritten when the safe queue capacity is reached.
- Completed dispensing records are retained and retried until acknowledged.
- Cached kiosk state is refreshed approximately every 30 seconds and retained across restarts.

NTP time synchronization is required before sensor readings or dispensing events can be timestamped and queued. The firmware allows the network time zone and NTP servers to remain connected to the dashboard's UTC timestamp format.

## Staff Valve Commands

The ESP32 polls for the latest staff valve command every second. Open commands are accepted only while:

- The dashboard API is configured and reachable.
- The kiosk is not in maintenance mode.
- The kiosk is not dispensing or processing an audit event.
- Sensor readings are fresh.
- The current condition is not Critical.

An accepted remote Open command closes automatically after 10 seconds, on stale or critical readings, or when maintenance mode becomes active. Close commands stop timed or remote dispensing. Command delivery and application are reported separately because this hardware does not include a valve-position sensor.

## Dashboard Integration

Configure the AquaGuard dashboard to accept:

- `POST /api/readings/batch`
- `POST /api/device/dispensing-events`
- `GET /api/device/kiosk-state`
- `GET /api/device/valve-command`
- `POST /api/device/valve-command/<id>/acknowledge`

Device API requests use the bearer token from `AQUAGUARD_DEVICE_TOKEN`. Do not place Cloudflare Access challenges or WAF rules that reject these device-token-authenticated routes.

Ensure the AquaGuard backend has the required database migrations applied before enabling updated firmware. When estimating dispensing volume, configure the dashboard flow rate with a calibrated value. The kiosk does not calculate liters or bottle equivalents until `DISPENSE_FLOW_RATE_LPM` is available and calibrated.

## Testing

1. Build and upload the firmware with placeholder secrets and confirm that backend uploads are disabled as expected.
2. Connect to the Wi-Fi network and open `/kiosk/` from the ESP32 IP address.
3. Verify that `/api/status` reports sensor values and a valid condition.
4. Test all three timed dispensing presets at a safe, expected valve load.
5. Confirm that the valve closes when the timer ends or a stop request is received.
6. Confirm that stale, critical, and maintenance states reject dispensing.
7. Configure the dashboard, Wi-Fi, CA certificate, and matching device token.
8. Verify reading uploads, completed dispensing events, kiosk state refresh, and remote valve command acknowledgements.
9. Disconnect the network and confirm that queued records remain and are uploaded after reconnection.
10. Restart the ESP32 and confirm queued and cached state recovery.
