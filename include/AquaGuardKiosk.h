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
  AquaGuardKiosk();

  void begin();
  void update();

 private:
  bool readingIsFresh() const;
  bool backendConfigured() const;
  void persistKioskState();
  void recoverKioskState();
  void loadKioskState();
  void refreshKioskState();
  void recordConditionSample(float tds, float turbidity);
  const char* currentCondition() const;
  void closeManualValve();
  void stopDispensing();
  void sendJson(int statusCode, JsonDocument& document);
  void serveKioskFile(const char* path, const char* contentType);
  bool acknowledgeValveCommand(uint64_t commandId, const char* result);
  void pollValveCommand();
  void configureKioskServer();
  void recoverReadingsQueue();
  void recoverDispensingQueue();
  void queueSensorReading();
  bool compactReadingsQueue(size_t acknowledgedCount);
  void flushReadingsQueue();
  bool queueCompletedDispense();
  bool compactDispensingQueue();
  void flushDispensingQueue();
  float samplePHSensor() const;
  float sampleTDSSensor() const;
  float sampleTurbiditySensor() const;
  String isoTimestamp() const;
  String isoTimestampAt(time_t timestamp) const;

  WebServer server;
  float latestPH = 0;
  float latestTDS = 0;
  float latestTurbidity = 0;
  float tdsHistory[KioskConfig::CONDITION_WINDOW_SIZE] = {0};
  float turbidityHistory[KioskConfig::CONDITION_WINDOW_SIZE] = {0};
  int sampleCount = 0;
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
  char activeDispensingMode[24] = "";
  String activeDispenseSourceId;
  String lastFilterServiceDate;
  unsigned long completedSessionCount = 0;
  float estimatedVolumeLiters = 0;
  float bottleEquivalents = 0;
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
  uint64_t lastValveCommandId = 0;
  bool lastValveCommandApplied = false;
  bool timeConfigured = false;
  bool networkAnnounced = false;
};
