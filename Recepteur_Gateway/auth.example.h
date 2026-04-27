#pragma once

/**
 * Gateway Configuration File
 * Copy this file to auth.h and fill in your actual credentials.
 * DO NOT commit auth.h to version control.
 */

// ---------------------------------------------------------
// Wireless Network Setup
// ---------------------------------------------------------

// Toggle between WPA2 Enterprise (true) and WPA2 Personal (false)
#define USE_WPA2_ENTERPRISE  true

// Basic WPA2 Personal 
const char* WIFI_SSID     = "YOUR_NETWORK_NAME";
const char* WIFI_PASSWORD = "YOUR_NETWORK_PASS";

// WPA2 Enterprise (PEAP)
const char* EAP_IDENTITY  = "EDUROAM_IDENTITY";
const char* EAP_USERNAME  = "EDUROAM_USER";
const char* EAP_PASSWORD  = "EDUROAM_PASS";

// ---------------------------------------------------------
// LLM API Settings (OpenAI Compatible)
// ---------------------------------------------------------
const char* OPENWEBUI_URL  = "YOUR_LLM_ENDPOINT_URL";
const char* API_KEY        = "YOUR_SECRET_API_KEY";
const char* MODEL_NAME     = "YOUR_MODEL_NAME";

// AI Persona: MAESTRO-PULSE
const char* SYSTEM_PROMPT  =
  "Act as MAESTRO-PULSE, an AI conductor controlling an IoT device's rhythm. "
  "You receive a raw sensor value (0-4095). Your task is to map this to an LED blink cadence. "
  "A higher sensor value equals a faster blinking rate. "
  "Output a 'blink_ms' value representing the full ON+OFF cycle time (range: 80ms to 1400ms). "
  "Keep the tempo changes smooth and musical. "
  "You MUST reply with raw JSON only. Do not use markdown blocks. Format: "
  "{\"msg\":\"a short poetic description of the current rhythm in French, max 60 chars, no emojis\",\"blink_ms\":123}";

// ---------------------------------------------------------
// MQTT Telemetry Settings
// ---------------------------------------------------------
const char* MQTT_BROKER    = "YOUR_BROKER_HOST";
const int   MQTT_PORT      = 443;
const char* MQTT_USER      = "YOUR_BROKER_USER";
const char* MQTT_PASS      = "YOUR_BROKER_PASS";
const char* MQTT_CLIENT_ID = "gateway-esp32-node";

// Target topic for publishing data
const char* MQTT_TOPIC_DATA   = "telemetry/gateway/pulse";
