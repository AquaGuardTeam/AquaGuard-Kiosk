#pragma once

#include "../hardware_config.h"

namespace KioskConfig {
// Board pin assignments sourced from the install-specific hardware configuration.
constexpr int PH_PIN = AQUAGUARD_PH_PIN;
constexpr int TDS_PIN = AQUAGUARD_TDS_PIN;
constexpr int TURBIDITY_PIN = AQUAGUARD_TURBIDITY_PIN;
constexpr int VALVE_CONTROL_PIN = AQUAGUARD_VALVE_CONTROL_PIN;

// Wi-Fi credentials, backend endpoints, and persistent LittleFS queue paths.
constexpr const char* WIFI_SSID = AQUAGUARD_WIFI_SSID;
constexpr const char* WIFI_PASSWORD = AQUAGUARD_WIFI_PASSWORD;
constexpr const char* READINGS_BATCH_URL = AQUAGUARD_API_HOST "/api/readings/batch";
constexpr const char* DISPENSING_EVENT_URL = AQUAGUARD_API_HOST "/api/device/dispensing-events";
constexpr const char* KIOSK_STATE_URL = AQUAGUARD_API_HOST "/api/device/kiosk-state";
constexpr const char* VALVE_COMMAND_URL = AQUAGUARD_API_HOST "/api/device/valve-command";
constexpr const char* VALVE_COMMAND_ACK_URL = AQUAGUARD_API_HOST "/api/device/valve-command/";
constexpr const char* DEVICE_TOKEN = AQUAGUARD_DEVICE_TOKEN;
constexpr const char* READINGS_QUEUE_PATH = "/readings.queue";
constexpr const char* READINGS_QUEUE_TEMP_PATH = "/readings.queue.tmp";
constexpr const char* DISPENSING_QUEUE_PATH = "/dispensing.queue";
constexpr const char* DISPENSING_QUEUE_TEMP_PATH = "/dispensing.queue.tmp";
constexpr const char* KIOSK_STATE_PATH = "/kiosk-state.json";
constexpr const char* KIOSK_STATE_TEMP_PATH = "/kiosk-state.tmp";

// Scheduling intervals and safety limits used by the kiosk loop.
constexpr unsigned long SAMPLE_INTERVAL_MS = AQUAGUARD_SAMPLE_INTERVAL_MS;
constexpr unsigned long DISPENSE_DURATION_MS = 10000;
constexpr unsigned long RECONNECT_INTERVAL_MS = 10000;
constexpr unsigned long QUEUE_FLUSH_INTERVAL_MS = 3000;
constexpr unsigned long KIOSK_STATE_REFRESH_INTERVAL_MS = 30000;
constexpr unsigned long VALVE_COMMAND_POLL_INTERVAL_MS = 1000;
constexpr unsigned long REMOTE_VALVE_OPEN_TIMEOUT_MS = 10000;
constexpr unsigned long MAX_READING_AGE_MS = SAMPLE_INTERVAL_MS * 3;
constexpr int CONDITION_WINDOW_SIZE = 5;

// Bound queued data and upload batch sizes to protect device storage and memory.
constexpr size_t MAX_QUEUE_BYTES = 8 * 1024 * 1024;
constexpr size_t FILESYSTEM_RESERVE_BYTES = 32 * 1024;
constexpr size_t MAX_UPLOAD_BATCH_SIZE = 20;
}
