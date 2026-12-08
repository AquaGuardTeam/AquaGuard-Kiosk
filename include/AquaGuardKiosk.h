#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "KioskConfig.h"

class AquaGuardKiosk {
 public:
  // Create the web server; call begin() once before entering the main loop.
  AquaGuardKiosk();

  // Initialize the device and service incoming work on each main-loop pass.
  void begin();
  void update();

 private:
  // Sensor status and water-condition evaluation.
  bool readingIsFresh() const;
  bool backendConfigured() const;
  // Persistent kiosk settings and remote state refresh.
  void persistKioskState();
  void recoverKioskState();
  void loadKioskState();
  void refreshKioskState();
  void recordConditionSample(float tds, float turbidity);
  const char* currentCondition() const;
  // Local and remote valve safety controls.
  void closeManualValve();
  void stopDispensing();
  void sendJson(int statusCode, JsonDocument& document);
  void serveKioskFile(const char* path, const char* contentType);
  bool acknowledgeValveCommand(uint64_t commandId, const char* result);
  void pollValveCommand();
  void configureKioskServer();
  // Durable queues for sensor readings and completed dispensing events.
  void recoverReadingsQueue();
  void recoverDispensingQueue();
  void queueSensorReading();
  bool compactReadingsQueue(size_t acknowledgedCount);
  void flushReadingsQueue();
  bool queueCompletedDispense();
  bool compactDispensingQueue();
  void flushDispensingQueue();
  // Sensor conversion and backend timestamp formatting.
  float samplePHSensor() const;
  float sampleTDSSensor() const;
  float sampleTurbiditySensor() const;
  String isoTimestamp() const;
  String isoTimestampAt(time_t timestamp) const;

  // HTTP server and latest sensor samples.
  WebServer server;
  float latestPH = 0;
  float latestTDS = 0;
  float latestTurbidity = 0;
  float tdsHistory[KioskConfig::CONDITION_WINDOW_SIZE] = {0};
  float turbidityHistory[KioskConfig::CONDITION_WINDOW_SIZE] = {0};
  int sampleCount = 0;
  // Current serving and device availability state.
  bool hasReading = false;
  bool dispensing = false;
  bool manualValveOpen = false;
  bool pendingDispenseAudit = false;
  bool clockWarningPrinted = false;
  bool queueFullWarningPrinted = false;
  bool filesystemReady = false;
  bool maintenanceMode = false;
  bool flowRateConfigured = false;
  bool hasVolumeEstimate = false;
  // Values restored from the kiosk-state cache or backend.
  char activeDispensingMode[24] = "";
  String activeDispenseSourceId;
  String lastFilterServiceDate;
  unsigned long completedSessionCount = 0;
  float estimatedVolumeLiters = 0;
  float bottleEquivalents = 0;
  // Millisecond and epoch markers used by scheduled work and audit records.
  unsigned long latestReadingAt = 0;
  unsigned long dispenseStartedAt = 0;
  time_t dispenseStartedEpoch = 0;
  unsigned long activeDispenseDurationMs = KioskConfig::DISPENSE_DURATION_MS;
  float completedDispenseDurationSeconds = 0;
  unsigned long previousSampleAt = 0;
  unsigned long previousReconnectAt = 0;
  unsigned long previousQueueFlushAt = 0;
  unsigned long previousKioskStateRefreshAt = 0;
  unsigned long previousValveCommandPollAt = 0;
  unsigned long previousDispenseAuditAttemptAt = 0;
  unsigned long manualValveOpenedAt = 0;
  // Last command result prevents duplicate remote opens from being applied twice.
  uint64_t lastValveCommandId = 0;
  bool lastValveCommandApplied = false;
  bool timeConfigured = false;
  bool networkAnnounced = false;
};
