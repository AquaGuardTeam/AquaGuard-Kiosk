#include "../include/AquaGuardKiosk.h"

#include <WiFi.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>

using namespace KioskConfig;

// Serialize an API response document and send it as JSON.
void AquaGuardKiosk::sendJson(int statusCode, JsonDocument& document) {
  String response;
  serializeJson(document, response);
  server.send(statusCode, "application/json", response);
}

// Serve a LittleFS asset without caching it so kiosk updates appear immediately.
void AquaGuardKiosk::serveKioskFile(const char* path, const char* contentType) {
  File file = LittleFS.open(path, "r");
  if (!file) {
    server.send(404, "text/plain", "Kiosk asset not found");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(file, contentType);
  file.close();
}

// Report whether a remote valve command was applied or rejected.
bool AquaGuardKiosk::acknowledgeValveCommand(uint64_t commandId, const char* result) {
  WiFiClientSecure secureClient;
  secureClient.setCACert(AQUAGUARD_CA_CERT);
  HTTPClient http;
  http.setConnectTimeout(500);
  http.setTimeout(500);
  char commandIdText[21];
  snprintf(commandIdText, sizeof(commandIdText), "%llu", static_cast<unsigned long long>(commandId));
  const String url = String(VALVE_COMMAND_ACK_URL) + commandIdText + "/acknowledge";
  if (!http.begin(secureClient, url)) return false;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + DEVICE_TOKEN);
  StaticJsonDocument<64> payload;
  payload["result"] = result;
  String body;
  serializeJson(payload, body);
  const int status = http.POST(body);
  http.end();
  return status == 200;
}

// Fetch one pending valve command, apply it only when safe, then acknowledge the result.
void AquaGuardKiosk::pollValveCommand() {
  if (WiFi.status() != WL_CONNECTED || !backendConfigured()) return;
  WiFiClientSecure secureClient;
  secureClient.setCACert(AQUAGUARD_CA_CERT);
  HTTPClient http;
  http.setConnectTimeout(500);
  http.setTimeout(500);
  if (!http.begin(secureClient, VALVE_COMMAND_URL)) return;
  http.addHeader("Authorization", String("Bearer ") + DEVICE_TOKEN);
  const int status = http.GET();
  if (status != 200) {
    http.end();
    return;
  }

  StaticJsonDocument<256> payload;
  const DeserializationError parseError = deserializeJson(payload, http.getString());
  http.end();
  if (parseError || payload["command"].isNull()) return;

  const uint64_t commandId = payload["id"] | static_cast<uint64_t>(0);
  const char* command = payload["command"] | "";
  if (commandId == 0) return;

  bool applied = false;
  // A repeated open command reuses its previous result instead of opening the valve twice.
  if (strcmp(command, "close") == 0) {
    manualValveOpen = false;
    stopDispensing();
    applied = true;
  } else if (strcmp(command, "open") == 0) {
    if (commandId == lastValveCommandId) {
      applied = lastValveCommandApplied;
    } else if (!maintenanceMode && !dispensing && !pendingDispenseAudit &&
               readingIsFresh() && strcmp(currentCondition(), "Critical") != 0) {
      manualValveOpen = true;
      manualValveOpenedAt = millis();
      digitalWrite(VALVE_CONTROL_PIN, HIGH);
      applied = true;
    }
  }

  if (commandId != lastValveCommandId) {
    lastValveCommandId = commandId;
    lastValveCommandApplied = applied;
  }
  if (!acknowledgeValveCommand(commandId, applied ? "applied" : "rejected")) {
    Serial.println("Valve command acknowledgement failed; the command will be retried safely.");
  }
}

// Register the kiosk page, status API, and local or remote dispensing controls.
void AquaGuardKiosk::configureKioskServer() {
  // Send browser requests at the site root to the kiosk interface.
  server.on("/", HTTP_GET, [this]() {
    server.sendHeader("Location", "/kiosk/");
    server.send(302, "text/plain", "Redirecting to kiosk");
  });
  server.on("/kiosk/", HTTP_GET, [this]() {
    serveKioskFile("/kiosk/index.html", "text/html; charset=utf-8");
  });
  server.on("/kiosk/kiosk.css", HTTP_GET, [this]() {
    serveKioskFile("/kiosk/kiosk.css", "text/css; charset=utf-8");
  });
  server.on("/kiosk/kiosk.js", HTTP_GET, [this]() {
    serveKioskFile("/kiosk/kiosk.js", "application/javascript; charset=utf-8");
  });
  server.on("/kiosk/resources/icons/cup.svg", HTTP_GET, [this]() {
    serveKioskFile("/kiosk/resources/icons/cup.svg", "image/svg+xml");
  });
  server.on("/kiosk/resources/icons/bottle.svg", HTTP_GET, [this]() {
    serveKioskFile("/kiosk/resources/icons/bottle.svg", "image/svg+xml");
  });
  server.on("/kiosk/resources/icons/tumbler.svg", HTTP_GET, [this]() {
    serveKioskFile("/kiosk/resources/icons/tumbler.svg", "image/svg+xml");
  });
  // Expose current readings and availability for the kiosk frontend.
  server.on("/api/status", HTTP_GET, [this]() {
    StaticJsonDocument<512> response;
    response["condition"] = currentCondition();
    response["dispensing"] = dispensing;
    response["manual_valve_open"] = manualValveOpen;
    response["available"] = readingIsFresh() && strcmp(currentCondition(), "Critical") != 0
        && !maintenanceMode && !manualValveOpen;
    response["maintenance_mode"] = maintenanceMode;
    response["session_count"] = completedSessionCount;
    response["flow_rate_configured"] = flowRateConfigured;
    if (hasVolumeEstimate) {
      response["estimated_volume_liters"] = estimatedVolumeLiters;
      response["bottle_equivalents"] = bottleEquivalents;
    } else {
      response["estimated_volume_liters"].set(nullptr);
      response["bottle_equivalents"].set(nullptr);
    }
    if (lastFilterServiceDate.length()) response["last_filter_service"] = lastFilterServiceDate;
    else response["last_filter_service"].set(nullptr);
    if (readingIsFresh()) {
      response["ph"] = latestPH;
      response["tds_ppm"] = latestTDS;
      response["turbidity_ntu"] = latestTurbidity;
    } else {
      response["ph"].set(nullptr);
      response["tds_ppm"].set(nullptr);
      response["turbidity_ntu"].set(nullptr);
    }
    sendJson(200, response);
  });
  // Validate a kiosk preset and open the valve for its configured serving duration.
  server.on("/api/dispense", HTTP_POST, [this]() {
    StaticJsonDocument<96> request;
    if (deserializeJson(request, server.arg("plain")) ||
        (request["mode"] != "cold" && request["mode"] != "room_temperature")) {
      StaticJsonDocument<96> response;
      response["error"] = "Mode must be cold or room_temperature";
      sendJson(400, response);
      return;
    }
    const unsigned int durationSeconds = request["duration_seconds"] | 0;
    if (durationSeconds != 3 && durationSeconds != 8 && durationSeconds != 12) {
      StaticJsonDocument<96> response;
      response["error"] = "Duration must match a supported cup, bottle, or tumbler preset";
      sendJson(400, response);
      return;
    }
    const char* mode = request["mode"];
    if (maintenanceMode || manualValveOpen || pendingDispenseAudit ||
        !readingIsFresh() || strcmp(currentCondition(), "Critical") == 0) {
      StaticJsonDocument<96> response;
      response["error"] = maintenanceMode ? "The kiosk is under maintenance"
          : manualValveOpen ? "Close the remote valve before starting a serving"
          : "Dispensing is blocked until readings are fresh and non-critical";
      response["condition"] = currentCondition();
      sendJson(409, response);
      return;
    }
    strncpy(activeDispensingMode, mode, sizeof(activeDispensingMode) - 1);
    activeDispensingMode[sizeof(activeDispensingMode) - 1] = '\0';
    activeDispenseDurationMs = durationSeconds * 1000UL;
    dispenseStartedEpoch = time(nullptr);
    activeDispenseSourceId = WiFi.macAddress();
    activeDispenseSourceId.replace(":", "");
    activeDispenseSourceId += "-";
    activeDispenseSourceId += String(millis());
    activeDispenseSourceId += "-";
    activeDispenseSourceId += String(random(0x7fffffff), HEX);
    dispensing = true;
    manualValveOpen = false;
    dispenseStartedAt = millis();
    digitalWrite(VALVE_CONTROL_PIN, HIGH);
    StaticJsonDocument<96> response;
    response["accepted"] = true;
    response["duration_seconds"] = durationSeconds;
    sendJson(200, response);
  });
  // Keep the control API compatible with clients that use the namespaced endpoint.
  server.on("/api/control/dispensing", HTTP_POST, [this]() {
    StaticJsonDocument<96> request;
    if (deserializeJson(request, server.arg("plain")) ||
        (request["mode"] != "cold" && request["mode"] != "room_temperature")) {
      StaticJsonDocument<96> response;
      response["error"] = "Mode must be cold or room_temperature";
      sendJson(400, response);
      return;
    }
    const unsigned int durationSeconds = request["duration_seconds"] | 0;
    if (durationSeconds != 3 && durationSeconds != 8 && durationSeconds != 12) {
      StaticJsonDocument<96> response;
      response["error"] = "Duration must match a supported cup, bottle, or tumbler preset";
      sendJson(400, response);
      return;
    }
    if (maintenanceMode || manualValveOpen || pendingDispenseAudit ||
        !readingIsFresh() || strcmp(currentCondition(), "Critical") == 0) {
      StaticJsonDocument<96> response;
      response["error"] = maintenanceMode ? "The kiosk is under maintenance"
          : manualValveOpen ? "Close the remote valve before starting a serving"
          : "Dispensing is blocked until readings are fresh and non-critical";
      response["condition"] = currentCondition();
      sendJson(409, response);
      return;
    }
    const char* mode = request["mode"];
    strncpy(activeDispensingMode, mode, sizeof(activeDispensingMode) - 1);
    activeDispensingMode[sizeof(activeDispensingMode) - 1] = '\0';
    activeDispenseDurationMs = durationSeconds * 1000UL;
    dispenseStartedEpoch = time(nullptr);
    activeDispenseSourceId = WiFi.macAddress();
    activeDispenseSourceId.replace(":", "");
    activeDispenseSourceId += "-";
    activeDispenseSourceId += String(millis());
    activeDispenseSourceId += "-";
    activeDispenseSourceId += String(random(0x7fffffff), HEX);
    dispensing = true;
    manualValveOpen = false;
    dispenseStartedAt = millis();
    digitalWrite(VALVE_CONTROL_PIN, HIGH);
    StaticJsonDocument<96> response;
    response["accepted"] = true;
    response["duration_seconds"] = durationSeconds;
    sendJson(200, response);
  });
  // Stop the active serving through either supported stop endpoint.
  server.on("/api/control/dispensing/stop", HTTP_POST, [this]() {
    stopDispensing();
    StaticJsonDocument<64> response;
    response["stopped"] = true;
    sendJson(200, response);
  });
  server.on("/api/stop", HTTP_POST, [this]() {
    stopDispensing();
    StaticJsonDocument<64> response;
    response["stopped"] = true;
    sendJson(200, response);
  });
  server.onNotFound([this]() { server.send(404, "text/plain", "Not found"); });
  server.begin();
}
