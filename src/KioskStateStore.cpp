#include "../include/AquaGuardKiosk.h"

#include <WiFi.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>

using namespace KioskConfig;

void AquaGuardKiosk::persistKioskState() {
  if (!filesystemReady) return;
  StaticJsonDocument<384> state;
  state["maintenance_mode"] = maintenanceMode;
  state["session_count"] = completedSessionCount;
  state["flow_rate_configured"] = flowRateConfigured;
  if (hasVolumeEstimate) {
    state["estimated_volume_liters"] = estimatedVolumeLiters;
    state["bottle_equivalents"] = bottleEquivalents;
  } else {
    state["estimated_volume_liters"].set(nullptr);
    state["bottle_equivalents"].set(nullptr);
  }
  state["last_filter_service"] = lastFilterServiceDate;

  File file = LittleFS.open(KIOSK_STATE_TEMP_PATH, "w");
  if (!file) return;
  const size_t expectedBytes = measureJson(state);
  const size_t writtenBytes = serializeJson(state, file);
  file.flush();
  file.close();
  if (writtenBytes != expectedBytes) {
    LittleFS.remove(KIOSK_STATE_TEMP_PATH);
    return;
  }
  LittleFS.remove(KIOSK_STATE_PATH);
  if (!LittleFS.rename(KIOSK_STATE_TEMP_PATH, KIOSK_STATE_PATH)) {
    Serial.println("Could not replace the cached kiosk state; recovery will retry after restart.");
  }
}

void AquaGuardKiosk::recoverKioskState() {
  if (!filesystemReady || !LittleFS.exists(KIOSK_STATE_TEMP_PATH)) return;
  if (!LittleFS.exists(KIOSK_STATE_PATH)) {
    LittleFS.rename(KIOSK_STATE_TEMP_PATH, KIOSK_STATE_PATH);
  } else {
    LittleFS.remove(KIOSK_STATE_TEMP_PATH);
  }
}

void AquaGuardKiosk::loadKioskState() {
  if (!filesystemReady) return;
  File file = LittleFS.open(KIOSK_STATE_PATH, "r");
  if (!file) return;
  StaticJsonDocument<384> state;
  if (!deserializeJson(state, file)) {
    maintenanceMode = state["maintenance_mode"] | false;
    completedSessionCount = state["session_count"] | 0UL;
    flowRateConfigured = state["flow_rate_configured"] | false;
    hasVolumeEstimate = !state["estimated_volume_liters"].isNull();
    if (hasVolumeEstimate) {
      estimatedVolumeLiters = state["estimated_volume_liters"].as<float>();
      bottleEquivalents = state["bottle_equivalents"] | 0.0f;
    }
    lastFilterServiceDate = state["last_filter_service"] | "";
  }
  file.close();
}

void AquaGuardKiosk::refreshKioskState() {
  if (!filesystemReady || WiFi.status() != WL_CONNECTED || !backendConfigured() || dispensing) return;
  WiFiClientSecure secureClient;
  secureClient.setCACert(AQUAGUARD_CA_CERT);
  HTTPClient http;
  http.setConnectTimeout(1500);
  http.setTimeout(2000);
  if (!http.begin(secureClient, KIOSK_STATE_URL)) return;
  http.addHeader("Authorization", String("Bearer ") + DEVICE_TOKEN);
  const int status = http.GET();
  if (status == 200) {
    StaticJsonDocument<512> state;
    if (!deserializeJson(state, http.getString())) {
      maintenanceMode = state["maintenance_mode"] | false;
      completedSessionCount = state["session_count"] | 0UL;
      flowRateConfigured = state["flow_rate_configured"] | false;
      hasVolumeEstimate = !state["estimated_volume_liters"].isNull();
      if (hasVolumeEstimate) {
        estimatedVolumeLiters = state["estimated_volume_liters"].as<float>();
        bottleEquivalents = state["bottle_equivalents"] | 0.0f;
      }
      lastFilterServiceDate = state["last_filter_service"] | "";
      persistKioskState();
    }
  }
  http.end();
}
