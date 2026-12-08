#include "../include/AquaGuardKiosk.h"

#include <WiFi.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>

using namespace KioskConfig;

// Start the kiosk's HTTP server on the standard web port.
AquaGuardKiosk::AquaGuardKiosk() : server(80) {}

// Sensor data is usable only while its last sample is within the freshness window.
bool AquaGuardKiosk::readingIsFresh() const {
  return hasReading && millis() - latestReadingAt <= MAX_READING_AGE_MS;
}

// Prevent uploads until the endpoint and credentials have been explicitly configured.
bool AquaGuardKiosk::backendConfigured() const {
  const String host = AQUAGUARD_API_HOST;
  return host.startsWith("https://") && host.length() > 8 &&
      host[host.length() - 1] != '/' &&
      strcmp(AQUAGUARD_API_HOST, "https://aquaguard.example.local") != 0 &&
         strcmp(DEVICE_TOKEN, "CHANGE_ME") != 0 && strlen(AQUAGUARD_CA_CERT) > 0;
}

// Keep a rolling window of readings for steadier water-condition decisions.
void AquaGuardKiosk::recordConditionSample(float tds, float turbidity) {
  if (sampleCount < CONDITION_WINDOW_SIZE) {
    tdsHistory[sampleCount] = tds;
    turbidityHistory[sampleCount] = turbidity;
    sampleCount += 1;
    return;
  }
  for (int index = 1; index < CONDITION_WINDOW_SIZE; index += 1) {
    tdsHistory[index - 1] = tdsHistory[index];
    turbidityHistory[index - 1] = turbidityHistory[index];
  }
  tdsHistory[CONDITION_WINDOW_SIZE - 1] = tds;
  turbidityHistory[CONDITION_WINDOW_SIZE - 1] = turbidity;
}

// Classify current water quality using both recent averages and the latest sample.
const char* AquaGuardKiosk::currentCondition() const {
  if (!readingIsFresh()) return "Unknown";
  float tdsTotal = 0;
  float turbidityTotal = 0;
  for (int index = 0; index < sampleCount; index += 1) {
    tdsTotal += tdsHistory[index];
    turbidityTotal += turbidityHistory[index];
  }
  const float tdsAverage = tdsTotal / sampleCount;
  const float turbidityAverage = turbidityTotal / sampleCount;
  const bool rawCritical = latestTDS >= AQUAGUARD_TDS_CRITICAL_PPM ||
                           latestTurbidity >= AQUAGUARD_TURBIDITY_CRITICAL_NTU;
  const bool averageCritical = tdsAverage >= AQUAGUARD_TDS_CRITICAL_PPM ||
                               turbidityAverage >= AQUAGUARD_TURBIDITY_CRITICAL_NTU;
  if (rawCritical || averageCritical) return "Critical";

  const bool levelWarning = tdsAverage >= AQUAGUARD_TDS_WARNING_PPM ||
                            turbidityAverage >= AQUAGUARD_TURBIDITY_WARNING_NTU;
  const bool trendWarning = sampleCount > 1 &&
      (latestTDS - tdsHistory[0] >= AQUAGUARD_TDS_RATE_WARNING_PPM ||
       latestTurbidity - turbidityHistory[0] >= AQUAGUARD_TURBIDITY_RATE_WARNING_NTU);
  if (levelWarning || trendWarning) return "Warning";
  return "Normal";
}

// Close a remotely opened valve and report why it was closed when possible.
void AquaGuardKiosk::closeManualValve() {
  if (!manualValveOpen) return;
  manualValveOpen = false;
  digitalWrite(VALVE_CONTROL_PIN, LOW);
  if (lastValveCommandId &&
      !acknowledgeValveCommand(lastValveCommandId, "auto_closed")) {
    Serial.println("The ESP32 closed the remote-open valve, but could not report the safety close.");
  }
}

// Stop dispensing, preserve its duration for audit, and ensure the valve is off.
void AquaGuardKiosk::stopDispensing() {
  if (dispensing) {
    completedDispenseDurationSeconds = (millis() - dispenseStartedAt) / 1000.0f;
    if (completedDispenseDurationSeconds <= 0) completedDispenseDurationSeconds = 0.1f;
    pendingDispenseAudit = true;
  }
  closeManualValve();
  digitalWrite(VALVE_CONTROL_PIN, LOW);
  dispensing = false;
}

// Initialize hardware, mount persisted kiosk data, connect to Wi-Fi, and start the web server.
void AquaGuardKiosk::begin() {
  Serial.begin(115200);
  analogReadResolution(12);
  pinMode(VALVE_CONTROL_PIN, OUTPUT);
  digitalWrite(VALVE_CONTROL_PIN, LOW);

  if (!LittleFS.begin(false)) {
    Serial.println("LittleFS mount failed; upload the kiosk filesystem image");
  } else {
    filesystemReady = true;
    recoverReadingsQueue();
    recoverDispensingQueue();
    recoverKioskState();
    loadKioskState();
  }
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.println("Kiosk web server started; connect to the configured Wi-Fi.");
  if (!backendConfigured()) {
    Serial.println("Backend uploads disabled: configure the HTTPS host, matching device token, and CA certificate.");
  }
  configureKioskServer();
}

// Convert the pH sensor's analog reading to the supported 0-14 range.
float AquaGuardKiosk::samplePHSensor() const { return constrain(analogRead(PH_PIN) / 4095.0 * 14.0, 0.0, 14.0); }

// Convert the TDS sensor's analog reading to an estimated ppm value.
float AquaGuardKiosk::sampleTDSSensor() const { return constrain(analogRead(TDS_PIN) / 4095.0 * 1000.0, 0.0, 1000.0); }

// Convert the turbidity sensor's analog reading to its configured measurement range.
float AquaGuardKiosk::sampleTurbiditySensor() const { return constrain(analogRead(TURBIDITY_PIN) / 4095.0 * 100.0, 0.0, 100.0); }

// Run the kiosk's non-blocking web, safety, sensor, queue, and connectivity tasks.
void AquaGuardKiosk::update() {
  server.handleClient();

  const unsigned long now = millis();
  // Stop serving immediately if the timer expires or readings show an unsafe condition.
  if (dispensing && (now - dispenseStartedAt >= activeDispenseDurationMs || !readingIsFresh() ||
                     strcmp(currentCondition(), "Critical") == 0)) {
    stopDispensing();
  }
  if (manualValveOpen &&
      (now - manualValveOpenedAt >= REMOTE_VALVE_OPEN_TIMEOUT_MS || !readingIsFresh() ||
       maintenanceMode || strcmp(currentCondition(), "Critical") == 0)) {
    closeManualValve();
  }
  if (now - previousValveCommandPollAt >= VALVE_COMMAND_POLL_INTERVAL_MS) {
    previousValveCommandPollAt = now;
    pollValveCommand();
  }
  if (!dispensing && pendingDispenseAudit && now - previousDispenseAuditAttemptAt >= 5000) {
    previousDispenseAuditAttemptAt = now;
    if (queueCompletedDispense()) pendingDispenseAudit = false;
  }

  // Configure the local clock once the network is available and announce the kiosk URL.
  if (!timeConfigured && WiFi.status() == WL_CONNECTED) {
    configTime(8 * 3600, 0, "pool.ntp.org", "time.nist.gov");
    timeConfigured = true;
  }
  if (WiFi.status() == WL_CONNECTED && !networkAnnounced) {
    Serial.print("Kiosk URL: http://");
    Serial.print(WiFi.localIP());
    Serial.println("/kiosk/");
    networkAnnounced = true;
  }
  if (WiFi.status() != WL_CONNECTED) networkAnnounced = false;

  // Refresh remote kiosk settings only when active valve work is not in progress.
  if (!dispensing && !manualValveOpen && !pendingDispenseAudit &&
      now - previousKioskStateRefreshAt >= KIOSK_STATE_REFRESH_INTERVAL_MS) {
    previousKioskStateRefreshAt = now;
    refreshKioskState();
  }

  // Sample sensors on schedule and retain each reading for upload and safety checks.
  if (now - previousSampleAt >= SAMPLE_INTERVAL_MS || !hasReading) {
    previousSampleAt = now;
    latestPH = samplePHSensor();
    latestTDS = sampleTDSSensor();
    latestTurbidity = sampleTurbiditySensor();
    recordConditionSample(latestTDS, latestTurbidity);
    latestReadingAt = millis();
    hasReading = true;
    if (strcmp(currentCondition(), "Critical") == 0) stopDispensing();
    queueSensorReading();
  }

  // Flush queued records while idle, preserving valve control responsiveness.
  if (!dispensing && !manualValveOpen && !pendingDispenseAudit &&
      now - previousQueueFlushAt >= QUEUE_FLUSH_INTERVAL_MS) {
    previousQueueFlushAt = now;
    flushReadingsQueue();
    flushDispensingQueue();
  }

  // Retry Wi-Fi periodically instead of blocking the kiosk loop while disconnected.
  if (WiFi.status() != WL_CONNECTED && now - previousReconnectAt >= RECONNECT_INTERVAL_MS) {
    previousReconnectAt = now;
    WiFi.reconnect();
  }
}

// Format a UTC timestamp in the ISO 8601 form expected by the backend.
String AquaGuardKiosk::isoTimestampAt(time_t timestamp) const {
  struct tm tm;
  gmtime_r(&timestamp, &tm);
  char buffer[21];
  strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
  return String(buffer);
}

// Return the current time as a UTC ISO 8601 timestamp.
String AquaGuardKiosk::isoTimestamp() const {
  return isoTimestampAt(time(nullptr));
}
