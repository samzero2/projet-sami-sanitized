/*
 * ============================================================================
 *  auth.example.h — Exemple de configuration (sans secrets)
 *  Copie ce fichier en auth.h et remplis avec tes valeurs.
 * ============================================================================
 */
#pragma once

// ============================================================================
// CONFIGURATION WIFI
// ============================================================================

// true = WPA2 Entreprise (EAP-PEAP), false = WPA2 Personnel
#define USE_WPA2_ENTERPRISE  true

// --- WPA2 Personnel ---
const char* WIFI_SSID     = "VOTRE_WIFI_SSID";
const char* WIFI_PASSWORD = "VOTRE_WIFI_PASSWORD";

// --- WPA2 Entreprise (EAP-PEAP) ---
const char* EAP_IDENTITY  = "VOTRE_EAP_IDENTITY";
const char* EAP_USERNAME  = "VOTRE_EAP_USERNAME";
const char* EAP_PASSWORD  = "VOTRE_EAP_PASSWORD";

// ============================================================================
// CONFIGURATION LLM (format OpenAI)
// ============================================================================
const char* OPENWEBUI_URL  = "VOTRE_ENDPOINT_API";
const char* API_KEY        = "VOTRE_API_KEY";
const char* MODEL_NAME     = "zai-org/glm-5";

const char* SYSTEM_PROMPT  =
  "Tu es MAESTRO-PULSE, un chef d'orchestre numerique d'un objet IoT. "
  "Tu recois un potentiometre de 0 a 4095 et tu dois fixer la cadence d'une LED. "
  "Plus la valeur est haute, plus la LED doit clignoter vite. "
  "Tu dois choisir blink_ms (periode complete ON+OFF) entre 80 et 1400 ms. "
  "Evite les sauts absurdes, garde une progression musicale et coherente. "
  "Reponds UNIQUEMENT en JSON brut, sans markdown ni texte autour, format exact: "
  "{\"msg\":\"phrase poetique courte, 60 caracteres max, pas d'emoji\",\"blink_ms\":123}. "
  "La phrase doit etre originale a chaque tour et decrire l'ambiance du signal.";

// ============================================================================
// CONFIGURATION MQTT
// ============================================================================
const char* MQTT_BROKER    = "VOTRE_MQTT_BROKER";
const int   MQTT_PORT      = 443;
const char* MQTT_USER      = "VOTRE_MQTT_USER";
const char* MQTT_PASS      = "VOTRE_MQTT_PASSWORD";
const char* MQTT_CLIENT_ID = "esp32-client";

// Topic MQTT
const char* MQTT_TOPIC_DATA   = "esp32/device/data";
