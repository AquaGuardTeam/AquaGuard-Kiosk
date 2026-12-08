#include "../include/AquaGuardKiosk.h"

#include <WiFi.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>

using namespace KioskConfig;

// Restore a readings queue left in its temporary path by an interrupted rewrite.
void AquaGuardKiosk::recoverReadingsQueue() {
  if (!filesystemReady || !LittleFS.exists(READINGS_QUEUE_TEMP_PATH)) return;
  if (!LittleFS.exists(READINGS_QUEUE_PATH)) {
    LittleFS.rename(READINGS_QUEUE_TEMP_PATH, READINGS_QUEUE_PATH);
  } else {
    LittleFS.remove(READINGS_QUEUE_TEMP_PATH);
  }
}

// Recover the dispensing audit queue using the same temporary-file rule.
void AquaGuardKiosk::recoverDispensingQueue() {
  if (!filesystemReady || !LittleFS.exists(DISPENSING_QUEUE_TEMP_PATH)) return;
  if (!LittleFS.exists(DISPENSING_QUEUE_PATH)) {
    LittleFS.rename(DISPENSING_QUEUE_TEMP_PATH, DISPENSING_QUEUE_PATH);
  } else {
    LittleFS.remove(DISPENSING_QUEUE_TEMP_PATH);
  }
}

// Add the latest sensor sample to the persistent upload queue as one JSON record.
void AquaGuardKiosk::queueSensorReading() {
  if (!filesystemReady) return;
  const time_t capturedAt = time(nullptr);
  // Use NTP-backed timestamps so each queued reading has a meaningful event time.
  if (capturedAt < 1700000000) {
    if (!clockWarningPrinted) {
      Serial.println("Waiting for NTP time sync; sensor readings are not queued yet.");
      clockWarningPrinted = true;
    }
    return;
  }
  clockWarningPrinted = false;

  StaticJsonDocument<320> payload;
  payload["timestamp"] = isoTimestamp();
  payload["ph"] = latestPH;
  payload["tds_ppm"] = latestTDS;
  payload["turbidity_ntu"] = latestTurbidity;
  String sourceId = WiFi.macAddress();
  sourceId.replace(":", "");
  sourceId += "-";
  sourceId += String(static_cast<uint32_t>(capturedAt));
  payload["source_id"] = sourceId;

  String line;
  serializeJson(payload, line);
  const size_t recordBytes = line.length() + 1;
  File queueFile = LittleFS.open(READINGS_QUEUE_PATH, "a");
  if (!queueFile) {
    Serial.println("Could not open the LittleFS readings queue.");
    return;
  }
  const size_t queuedBytes = queueFile.size();
  const size_t totalBytes = LittleFS.totalBytes();
  const size_t usedBytes = LittleFS.usedBytes();
  const size_t freeBytes = totalBytes > usedBytes ? totalBytes - usedBytes : 0;
  // Reserve room to rewrite the queue safely during compaction.
  const size_t compactionSpaceNeeded = queuedBytes + 2 * recordBytes + FILESYSTEM_RESERVE_BYTES;
  if (queuedBytes + recordBytes > MAX_QUEUE_BYTES || freeBytes < compactionSpaceNeeded) {
    queueFile.close();
    if (!queueFullWarningPrinted) {
      Serial.println("Readings queue is at safe LittleFS capacity; existing samples are retained and new samples are not queued.");
      queueFullWarningPrinted = true;
    }
    return;
  }
  const size_t writtenBytes = queueFile.print(line) + queueFile.write('\n');
  queueFile.flush();
  queueFile.close();
  if (writtenBytes != recordBytes) {
    Serial.println("Could not fully write the sensor sample; queued history was retained.");
    return;
  }
  queueFullWarningPrinted = false;
}

// Remove only server-acknowledged readings, writing the remaining queue atomically.
bool AquaGuardKiosk::compactReadingsQueue(size_t acknowledgedCount) {
  File queueFile = LittleFS.open(READINGS_QUEUE_PATH, "r");
  if (!queueFile) return false;

  LittleFS.remove(READINGS_QUEUE_TEMP_PATH);
  File remainderFile = LittleFS.open(READINGS_QUEUE_TEMP_PATH, "w");
  if (!remainderFile) {
    queueFile.close();
    return false;
  }

  size_t skippedCount = 0;
  size_t copiedBytes = 0;
  bool copySucceeded = true;
  while (queueFile.available()) {
    String line = queueFile.readStringUntil('\n');
    if (line.isEmpty()) continue;
    if (skippedCount < acknowledgedCount) {
      skippedCount += 1;
      continue;
    }
    const size_t lineBytes = line.length() + 1;
    if (remainderFile.print(line) + remainderFile.write('\n') != lineBytes) {
      copySucceeded = false;
      break;
    }
    copiedBytes += lineBytes;
  }
  queueFile.close();
  remainderFile.flush();
  copySucceeded = copySucceeded && remainderFile.size() == copiedBytes;
  remainderFile.close();

  if (!copySucceeded || skippedCount != acknowledgedCount) {
    LittleFS.remove(READINGS_QUEUE_TEMP_PATH);
    return false;
  }
  if (!LittleFS.remove(READINGS_QUEUE_PATH)) return false;
  if (!LittleFS.rename(READINGS_QUEUE_TEMP_PATH, READINGS_QUEUE_PATH)) {
    recoverReadingsQueue();
    return false;
  }
  return true;
}

// Send a bounded batch of queued readings and compact it only after full acknowledgement.
void AquaGuardKiosk::flushReadingsQueue() {
  if (!filesystemReady || WiFi.status() != WL_CONNECTED || !backendConfigured() || dispensing) return;
  File queueFile = LittleFS.open(READINGS_QUEUE_PATH, "r");
  if (!queueFile) return;

  DynamicJsonDocument payload(6144);
  JsonArray readings = payload.createNestedArray("readings");
  size_t batchCount = 0;
  // Stop at the batch limit so uploads fit the backend's expected request size.
  while (queueFile.available() && batchCount < MAX_UPLOAD_BATCH_SIZE) {
    String line = queueFile.readStringUntil('\n');
    if (line.isEmpty()) continue;
    StaticJsonDocument<320> reading;
    if (deserializeJson(reading, line)) {
      queueFile.close();
      Serial.println("Invalid record in the LittleFS readings queue; queue was retained.");
      return;
    }
    readings.add(reading.as<JsonObjectConst>());
    batchCount += 1;
  }
  queueFile.close();
  if (batchCount == 0 || payload.overflowed()) return;

  String body;
  serializeJson(payload, body);
  WiFiClientSecure secureClient;
  secureClient.setCACert(AQUAGUARD_CA_CERT);
  HTTPClient http;
  http.setConnectTimeout(2000);
  http.setTimeout(3000);
  if (!http.begin(secureClient, READINGS_BATCH_URL)) {
    Serial.println("Could not initialize the HTTPS queue upload.");
    return;
  }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + DEVICE_TOKEN);
  const int status = http.POST(body);
  String responseBody = status == 200 ? http.getString() : "";
  http.end();

  // Keep the original queue unless the backend confirms every record in this batch.
  DynamicJsonDocument response(4096);
  if (status != 200 || deserializeJson(response, responseBody) ||
      response["processed_count"].as<size_t>() != batchCount) {
    Serial.printf("Queued readings upload failed (HTTP %d); samples retained.\n", status);
    return;
  }
  if (!compactReadingsQueue(batchCount)) {
    Serial.println("Could not safely compact acknowledged readings; original queue retained for retry.");
    return;
  }
  Serial.printf("Uploaded and acknowledged %u queued readings.\n", static_cast<unsigned>(batchCount));
}

// Persist a completed dispensing session for later delivery to the audit endpoint.
bool AquaGuardKiosk::queueCompletedDispense() {
  if (!filesystemReady) return false;
  StaticJsonDocument<192> payload;
  payload["mode"] = activeDispensingMode;
  payload["duration_seconds"] = completedDispenseDurationSeconds;
  payload["source_id"] = activeDispenseSourceId;
  if (dispenseStartedEpoch >= 1700000000) {
    payload["started_at"] = isoTimestampAt(dispenseStartedEpoch);
  }
  String line;
  serializeJson(payload, line);
  const size_t recordBytes = line.length() + 1;
  File queueFile = LittleFS.open(DISPENSING_QUEUE_PATH, "a");
  if (!queueFile) return false;
  const size_t queuedBytes = queueFile.size();
  const size_t totalBytes = LittleFS.totalBytes();
  const size_t usedBytes = LittleFS.usedBytes();
  const size_t freeBytes = totalBytes > usedBytes ? totalBytes - usedBytes : 0;
  if (queuedBytes + recordBytes > MAX_QUEUE_BYTES ||
      freeBytes < queuedBytes + 2 * recordBytes + FILESYSTEM_RESERVE_BYTES) {
    queueFile.close();
    Serial.println("Dispensing audit queue is full; existing completed sessions are retained.");
    return false;
  }
  const size_t writtenBytes = queueFile.print(line) + queueFile.write('\n');
  queueFile.flush();
  queueFile.close();
  return writtenBytes == recordBytes;
}

// Remove the one dispensing event acknowledged by the backend without losing later events.
bool AquaGuardKiosk::compactDispensingQueue() {
  File queueFile = LittleFS.open(DISPENSING_QUEUE_PATH, "r");
  if (!queueFile) return false;
  LittleFS.remove(DISPENSING_QUEUE_TEMP_PATH);
  File remainderFile = LittleFS.open(DISPENSING_QUEUE_TEMP_PATH, "w");
  if (!remainderFile) {
    queueFile.close();
    return false;
  }

  bool skippedAcknowledged = false;
  bool copySucceeded = true;
  size_t copiedBytes = 0;
  while (queueFile.available()) {
    String line = queueFile.readStringUntil('\n');
    if (line.length() == 0) continue;
    // The upload sends only the first event, so retain every record after that one.
    if (!skippedAcknowledged) {
      skippedAcknowledged = true;
      continue;
    }
    const size_t lineBytes = line.length() + 1;
    if (remainderFile.print(line) + remainderFile.write('\n') != lineBytes) {
      copySucceeded = false;
      break;
    }
    copiedBytes += lineBytes;
  }
  queueFile.close();
  remainderFile.flush();
  copySucceeded = copySucceeded && remainderFile.size() == copiedBytes;
  remainderFile.close();
  if (!copySucceeded || !skippedAcknowledged) {
    LittleFS.remove(DISPENSING_QUEUE_TEMP_PATH);
    return false;
  }
  if (!LittleFS.remove(DISPENSING_QUEUE_PATH)) return false;
  if (!LittleFS.rename(DISPENSING_QUEUE_TEMP_PATH, DISPENSING_QUEUE_PATH)) {
    recoverDispensingQueue();
    return false;
  }
  return true;
}

// Upload the oldest completed dispensing event, retaining it until the server accepts it.
void AquaGuardKiosk::flushDispensingQueue() {
  if (!filesystemReady || WiFi.status() != WL_CONNECTED || !backendConfigured() || dispensing) return;
  File queueFile = LittleFS.open(DISPENSING_QUEUE_PATH, "r");
  if (!queueFile) return;
  String line = queueFile.readStringUntil('\n');
  queueFile.close();
  if (line.length() == 0) return;

  StaticJsonDocument<256> event;
  if (deserializeJson(event, line)) {
    Serial.println("Invalid record in the LittleFS dispensing queue; queue was retained.");
    return;
  }
  String body;
  serializeJson(event, body);
  WiFiClientSecure secureClient;
  secureClient.setCACert(AQUAGUARD_CA_CERT);
  HTTPClient http;
  http.setConnectTimeout(1500);
  http.setTimeout(2000);
  if (!http.begin(secureClient, DISPENSING_EVENT_URL)) return;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + DEVICE_TOKEN);
  const int status = http.POST(body);
  if (status != 201 && status != 200) Serial.printf("Dispensing audit upload failed (HTTP %d); retrying.\n", status);
  http.end();
  if (status == 201 || status == 200) compactDispensingQueue();
}
