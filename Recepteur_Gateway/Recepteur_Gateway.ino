// ---------------------------------------------------------------------------
//  Receiver Node — LoRa gateway with AI + MQTT
//  Hardware: LilyGO T-Beam S3 Supreme (ESP32-S3 / SX1262)
//  Receives LoRa, queries LLM, publishes MQTT, replies back via LoRa
// ---------------------------------------------------------------------------

#include <WiFi.h>
#include <esp_wpa2.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "mqtt_client.h"
#include <RadioLib.h>
#include <ArduinoJson.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <XPowersLib.h>

#include "auth.h"

// --- Hardware mapping ---
#define BTN_PIN       0
#define RX_LED_PIN    2
#define I2C0_SDA      17
#define I2C0_SCL      18
#define I2C1_SDA      42
#define I2C1_SCL      41
#define SPI_CLK       12
#define SPI_MISO_PIN  13
#define SPI_MOSI_PIN  11
#define SX_NSS        10
#define SX_RST        5
#define SX_IRQ        1
#define SX_BUSY       4

// --- Radio ---
#define RF_FREQ       868.0
#define RF_BW         125.0
#define RF_SF         10
#define RF_CR         7
#define RF_SYNC       0x67
#define RF_PWR        17
#define RF_PREAM      16
#define TCXO_VOLT     1.8

// --- LED PWM (v2/v3 compat) ---
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
  #define rxLedInit()  ledcAttach(RX_LED_PIN, 5000, 8)
  #define rxLedSet(v)  ledcWrite(RX_LED_PIN, (v))
#else
  #define rxLedInit()  do { ledcSetup(1, 5000, 8); ledcAttachPin(RX_LED_PIN, 1); } while(0)
  #define rxLedSet(v)  ledcWrite(1, (v))
#endif

#define AI_TIMEOUT_MS  60000

// --- Peripherals ---
SPIClass hspi(HSPI);
SX1262 lora = new Module(SX_NSS, SX_IRQ, SX_RST, SX_BUSY, hspi);
U8G2_SH1106_128X64_NONAME_F_HW_I2C screen(U8G2_R0, U8X8_PIN_NONE);
XPowersAXP2101 power;
esp_mqtt_client_handle_t broker = NULL;

// --- TLS root CA (kept for future WSS use) ---
static const char ROOT_CA[] PROGMEM = R"EOF(
-----BEGIN CERTIFICATE-----
MIIB3DCCAYOgAwIBAgINAgPlfvU/k/2lCSGypjAKBggqhkjOPQQDAjBQMSQwIgYD
VQQLExtHbG9iYWxTaWduIEVDQyBSb290IENBIC0gUjQxEzARBgNVBAoTCkdsb2Jh
bFNpZ24xEzARBgNVBAMTCkdsb2JhbFNpZ24wHhcNMTIxMTEzMDAwMDAwWhcNMzgw
MTE5MDMxNDA3WjBQMSQwIgYDVQQLExtHbG9iYWxTaWduIEVDQyBSb290IENBIC0g
UjQxEzARBgNVBAoTCkdsb2JhbFNpZ24xEzARBgNVBAMTCkdsb2JhbFNpZ24wWTAT
BgcqhkjOPQIBBggqhkjOPQMBBwNCAAS4xnnTj2wlDp8uORkcA6SumuU5BwkWymOx
uYb4ilfBV85C+nOh92VC/x7BALJucw7/xyHlGKSq2XE/qNS5zowdo0IwQDAOBgNV
HQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4EFgQUVLB7rUW44kB/
+wpu+74zyTyjhNUwCgYIKoZIzj0EAwIDRwAwRAIgIk90crlgr/HmnKAWBVBfw147
bmF0774BxL4YSFlhgjICICadVGNA3jdgUM/I2O2dgq43mLyjj0xMqTQrbO/7lZsm
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICjjCCAjOgAwIBAgIQf/NXaJvCTjAtkOGKQb0OHzAKBggqhkjOPQQDAjBQMSQw
IgYDVQQLExtHbG9iYWxTaWduIEVDQyBSb290IENBIC0gUjQxEzARBgNVBAoTCkds
b2JhbFNpZ24xEzARBgNVBAMTCkdsb2JhbFNpZ24wHhcNMjMxMjEzMDkwMDAwWhcN
MjkwMjIwMTQwMDAwWjA7MQswCQYDVQQGEwJVUzEeMBwGA1UEChMVR29vZ2xlIFRy
dXN0IFNlcnZpY2VzMQwwCgYDVQQDEwNXRTEwWTATBgcqhkjOPQIBBggqhkjOPQMB
BwNCAARvzTr+Z1dHTCEDhUDCR127WEcPQMFcF4XGGTfn1XzthkubgdnXGhOlCgP4
mMTG6J7/EFmPLCaY9eYmJbsPAvpWo4IBAjCB/zAOBgNVHQ8BAf8EBAMCAYYwHQYD
VR0lBBYwFAYIKwYBBQUHAwEGCCsGAQUFBwMCMBIGA1UdEwEB/wQIMAYBAf8CAQAw
HQYDVR0OBBYEFJB3kjVnxP+ozKnme9mAeXvMk/k4MB8GA1UdIwQYMBaAFFSwe61F
uOJAf/sKbvu+M8k8o4TVMDYGCCsGAQUFBwEBBCowKDAmBggrBgEFBQcwAoYaaHR0
cDovL2kucGtpLmdvb2cvZ3NyNC5jcnQwLQYDVR0fBCYwJDAioCCgHoYcaHR0cDov
L2MucGtpLmdvb2cvci9nc3I0LmNybDATBgNVHSAEDDAKMAgGBmeBDAECATAKBggq
hkjOPQQDAgNJADBGAiEAokJL0LgR6SOLR02WWxccAq3ndXp4EMRveXMUVUxMWSMC
IQDspFWa3fj7nLgouSdkcPy1SdOR2AGm9OQWs7veyXsBwA==
-----END CERTIFICATE-----
)EOF";

// --- State ---
volatile bool rxPending = false;
bool radioReady = false, wifiUp = false, brokerUp = false;
int  curPot = 0, curPct = 0;
uint32_t curMsgId = 0;
String lastAiText = "";
int    lastBlinkMs = 900;
int    rxRSSI = 0;
float  rxSNR = 0;
uint32_t rxCount = 0;
bool   rxLedOn = false;
unsigned long rxLedTimer = 0;

IRAM_ATTR void onDio1() { rxPending = true; }

// --------------- Hardware init ---------------

void setupPower() {
  if (!power.init(Wire1, AXP2101_SLAVE_ADDRESS, I2C1_SDA, I2C1_SCL)) {
    Serial.println(F("PMU: absent")); return;
  }
  Serial.println(F("PMU: OK"));
  power.setALDO1Voltage(3300); power.enableALDO1();
  power.setALDO2Voltage(3300); power.enableALDO2();
  power.setALDO3Voltage(3300); power.enableALDO3();
  power.setALDO4Voltage(3300); power.enableALDO4();
  power.setBLDO1Voltage(3300); power.enableBLDO1();
  power.setBLDO2Voltage(3300); power.enableBLDO2();
  power.setDC3Voltage(3300);   power.enableDC3();
  power.setDC5Voltage(3300);   power.enableDC5();
  power.setChargingLedMode(XPOWERS_CHG_LED_CTRL_CHG);
}

void setupRadio() {
  hspi.begin(SPI_CLK, SPI_MISO_PIN, SPI_MOSI_PIN, SX_NSS);
  Serial.print(F("Radio: "));
  int r = lora.begin(RF_FREQ, RF_BW, RF_SF, RF_CR, RF_SYNC, RF_PWR, RF_PREAM, TCXO_VOLT, false);
  if (r != RADIOLIB_ERR_NONE) { Serial.printf("FAIL %d\n", r); return; }
  Serial.println(F("OK"));
  radioReady = true;
  lora.setCRC(2);
  lora.setDio1Action(onDio1);
  lora.startReceive();
}

// --------------- WiFi ---------------

void joinWifi() {
  Serial.println(F("WiFi: connecting..."));
  oledMsg("WiFi...", WIFI_SSID);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_STA);
  delay(100);
  if (USE_WPA2_ENTERPRISE) {
    esp_wifi_sta_wpa2_ent_set_identity((uint8_t*)EAP_IDENTITY, strlen(EAP_IDENTITY));
    esp_wifi_sta_wpa2_ent_set_username((uint8_t*)EAP_USERNAME, strlen(EAP_USERNAME));
    esp_wifi_sta_wpa2_ent_set_password((uint8_t*)EAP_PASSWORD, strlen(EAP_PASSWORD));
    esp_wifi_sta_wpa2_ent_enable();
    WiFi.begin(WIFI_SSID);
  } else {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print('.'); }
  wifiUp = (WiFi.status() == WL_CONNECTED);
  if (wifiUp) {
    Serial.printf("\nWiFi: %s\n", WiFi.localIP().toString().c_str());
    oledMsg("WiFi OK", WiFi.localIP().toString().c_str());
  } else {
    Serial.println(F("\nWiFi: FAILED"));
    oledMsg("WiFi FAIL", "check auth.h");
  }
  delay(1000);
}

// --------------- MQTT ---------------

static void onMqttEvent(void *arg, esp_event_base_t base, int32_t id, void *data) {
  esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)data;
  switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
      brokerUp = true;
      Serial.println(F("MQTT: connected"));
      break;
    case MQTT_EVENT_DISCONNECTED:
      brokerUp = false;
      Serial.println(F("MQTT: disconnected"));
      break;
    case MQTT_EVENT_ERROR:
      Serial.printf("MQTT err type=%d\n", ev->error_handle->error_type);
      if (ev->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT)
        Serial.printf("  sock errno=%d\n", ev->error_handle->esp_transport_sock_errno);
      if (ev->error_handle->error_type == MQTT_ERROR_TYPE_ESP_TLS)
        Serial.printf("  tls=0x%lx stack=0x%lx\n",
                      ev->error_handle->esp_tls_last_esp_err,
                      ev->error_handle->esp_tls_stack_err);
      break;
    case MQTT_EVENT_PUBLISHED:
      Serial.printf("MQTT: published id=%d\n", ev->msg_id);
      break;
    default: break;
  }
}

static char brokerUri[128];

void startMqtt() {
  if (!wifiUp) return;
  if (broker) { esp_mqtt_client_stop(broker); esp_mqtt_client_destroy(broker); broker = NULL; }

  snprintf(brokerUri, sizeof(brokerUri), "ws://%s:%d/mqtt", MQTT_BROKER, 80);
  esp_mqtt_client_config_t cfg = {};
  cfg.broker.address.uri                = brokerUri;
  cfg.credentials.username              = MQTT_USER;
  cfg.credentials.authentication.password = MQTT_PASS;
  cfg.credentials.client_id             = MQTT_CLIENT_ID;
  cfg.session.keepalive                 = 120;
  cfg.buffer.size                       = 1024;

  broker = esp_mqtt_client_init(&cfg);
  esp_mqtt_client_register_event(broker, (esp_mqtt_event_id_t)ESP_EVENT_ANY_ID, onMqttEvent, NULL);
  esp_mqtt_client_start(broker);
  Serial.printf("MQTT: starting %s\n", brokerUri);

  unsigned long t = millis();
  while (!brokerUp && millis() - t < 5000) delay(100);
  Serial.printf("MQTT: %s\n", brokerUp ? "OK" : "pending...");
}

void mqttSend(int pot, int pct, const String& aiMsg, int blinkMs) {
  if (!brokerUp || !broker) { Serial.println(F("MQTT: offline, skip")); return; }
  String txt = "Pot:" + String(pot) + " (" + String(pct) + "%) | Cadence:" + String(blinkMs) + "ms | AI: " + aiMsg;
  int r = esp_mqtt_client_publish(broker, MQTT_TOPIC_DATA, txt.c_str(), 0, 0, 0);
  Serial.println(r >= 0 ? ("MQTT: " + txt) : String(F("MQTT: pub failed")));
}

// --------------- OLED ---------------

void oledSplash() {
  screen.clearBuffer();
  screen.setFont(u8g2_font_5x7_tf);
  screen.drawStr(10, 20, "RECEIVER NODE");
  screen.drawStr(10, 34, "LoRa -> AI -> MQTT");
  screen.drawStr(10, 48, "Gateway active");
  screen.sendBuffer();
  delay(2000);
}

void oledMsg(const char* a, const char* b) {
  screen.clearBuffer();
  screen.setFont(u8g2_font_5x7_tf);
  screen.drawStr(0, 20, a);
  screen.drawStr(0, 38, b);
  screen.sendBuffer();
}

void oledDashboard() {
  screen.clearBuffer();
  char ln[64];
  screen.setFont(u8g2_font_4x6_tf);
  snprintf(ln, sizeof(ln), "W:%c M:%c R:%c Pot:%d(%d%%)",
           wifiUp ? '+' : '-', brokerUp ? '+' : '-', radioReady ? '+' : '-', curPot, curPct);
  screen.drawStr(0, 6, ln);
  screen.drawHLine(0, 8, 128);

  if (rxCount > 0) {
    // Show full AI text with word wrap (4x6 font = ~32 chars/line)
    const int CPL = 32, LH = 8, MAX_L = 7;
    int y = 15, pos = 0, line = 0;
    while (pos < (int)lastAiText.length() && line < MAX_L) {
      int left = lastAiText.length() - pos;
      int take = min(left, CPL);
      if (left > CPL) {
        int sp = -1;
        for (int i = take - 1; i > take / 2; i--)
          if (lastAiText.charAt(pos + i) == ' ') { sp = i; break; }
        if (sp > 0) take = sp + 1;
      }
      String seg = lastAiText.substring(pos, pos + take);
      seg.trim();
      screen.drawStr(0, y, seg.c_str());
      pos += take; y += LH; line++;
    }
  } else {
    screen.setFont(u8g2_font_5x7_tf);
    screen.drawStr(10, 30, "Listening...");
    int d = (millis() / 500) % 4;
    String dots = "";
    for (int i = 0; i < d; i++) dots += '.';
    screen.drawStr(75, 30, dots.c_str());
  }
  screen.sendBuffer();
}

// --------------- AI ---------------

int clampBlink(int v) { return constrain(v, 80, 1400); }

String queryAI(int potVal) {
  if (WiFi.status() != WL_CONNECTED) {
    wifiUp = false;
    return "{\"msg\":\"WiFi lost\",\"blink_ms\":1200}";
  }
  WiFiClientSecure tls;
  tls.setInsecure();
  HTTPClient http;
  http.begin(tls, OPENWEBUI_URL);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + API_KEY);
  http.setTimeout(AI_TIMEOUT_MS);

  JsonDocument req;
  req["model"] = MODEL_NAME;
  JsonArray msgs = req["messages"].to<JsonArray>();
  JsonObject sys = msgs.add<JsonObject>(); sys["role"] = "system"; sys["content"] = SYSTEM_PROMPT;
  JsonObject usr = msgs.add<JsonObject>(); usr["role"] = "user";   usr["content"] = "potentiometre: " + String(potVal);

  String body;
  serializeJson(req, body);
  Serial.println(F("AI: request sent..."));

  int code = http.POST(body);
  String result;
  if (code == 200) {
    String resp = http.getString();
    JsonDocument j;
    if (deserializeJson(j, resp) == DeserializationError::Ok)
      result = j["choices"][0]["message"]["content"].as<String>();
    else
      result = "{\"msg\":\"parse error\",\"blink_ms\":1200}";
    Serial.println("AI raw: " + result);
  } else {
    result = "{\"msg\":\"HTTP " + String(code) + "\",\"blink_ms\":1200}";
    Serial.printf("AI: HTTP %d\n", code);
  }
  http.end();
  return result;
}

void parseAIResponse(String raw, int pot, String& msg, int& blink) {
  raw.replace("```json", ""); raw.replace("```", ""); raw.trim();
  JsonDocument d;
  if (deserializeJson(d, raw) == DeserializationError::Ok && d.containsKey("msg") && d.containsKey("blink_ms")) {
    msg = d["msg"].as<String>();
    blink = clampBlink(d["blink_ms"] | blink);
    return;
  }
  int a = raw.indexOf('{'), b = raw.lastIndexOf('}');
  if (a >= 0 && b > a) {
    JsonDocument d2;
    if (deserializeJson(d2, raw.substring(a, b + 1)) == DeserializationError::Ok) {
      msg = d2["msg"] | "unavailable";
      blink = clampBlink(d2["blink_ms"] | blink);
      return;
    }
  }
  msg = raw.substring(0, 60);
  blink = clampBlink(map(pot, 0, 4095, 1200, 120));
  Serial.println(F("AI: fallback plain text"));
}

// --------------- LoRa packet handler ---------------

void processPacket() {
  String data;
  int s = lora.readData(data);
  if (s != RADIOLIB_ERR_NONE) { Serial.printf("RX err %d\n", s); lora.startReceive(); return; }

  rxRSSI = lora.getRSSI();
  rxSNR  = lora.getSNR();
  rxCount++;

  Serial.printf("\n==== Packet #%lu ====\n", rxCount);
  Serial.println("Data: " + data);
  Serial.printf("RSSI=%d SNR=%.1f\n", rxRSSI, rxSNR);

  // Parse sender JSON — uses "n","raw","prc" fields
  JsonDocument pkt;
  if (deserializeJson(pkt, data) == DeserializationError::Ok) {
    curMsgId = pkt["n"] | 0;
    curPot   = pkt["raw"] | 0;
    curPct   = pkt["prc"] | 0;
  } else {
    curPot = data.toInt();
    curPct = map(curPot, 0, 4095, 0, 100);
    Serial.println(F("JSON fail, using raw int"));
  }
  Serial.printf("Pot=%d Pct=%d%%\n", curPot, curPct);
  oledMsg("Received!", ("Pot: " + String(curPot) + " -> AI...").c_str());

  // Query AI
  String aiRaw = queryAI(curPot);
  String aiMsg;
  int blink = lastBlinkMs;
  parseAIResponse(aiRaw, curPot, aiMsg, blink);
  lastAiText  = aiMsg;
  lastBlinkMs = blink;
  Serial.println("AI msg: " + aiMsg);
  Serial.printf("Blink: %d ms\n", blink);

  // Publish MQTT
  mqttSend(curPot, curPct, aiMsg, blink);

  // Reply to sender via LoRa
  JsonDocument reply;
  reply["msg"]      = aiMsg;
  reply["blink_ms"] = blink;
  String replyStr;
  serializeJson(reply, replyStr);

  Serial.println("TX reply: " + replyStr);
  oledMsg("Replying...", (String(blink) + " ms").c_str());
  int tx = lora.transmit(replyStr);
  rxPending = false;
  if (tx == RADIOLIB_ERR_NONE) Serial.println(F("TX OK"));
  else                         Serial.println("TX err " + String(tx));

  lora.startReceive();
  Serial.println(F("==================\n"));
  oledDashboard();
}

// ===================== SETUP & LOOP =====================

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println(F("\n--- Receiver Node ---\n"));

  Wire.begin(I2C0_SDA, I2C0_SCL);
  Wire1.begin(I2C1_SDA, I2C1_SCL);
  setupPower();

  screen.begin();
  screen.enableUTF8Print();
  screen.setContrast(220);
  oledSplash();

  pinMode(BTN_PIN, INPUT_PULLUP);
  rxLedInit();
  rxLedSet(0);

  setupRadio();
  joinWifi();
  startMqtt();

  oledMsg("Ready", "Listening LoRa...");
  delay(1000);
  oledDashboard();
}

void loop() {
  // WiFi reconnect
  if (WiFi.status() != WL_CONNECTED) {
    wifiUp = false; brokerUp = false;
    static unsigned long lastRetry = 0;
    if (millis() - lastRetry > 15000) { lastRetry = millis(); joinWifi(); if (wifiUp) startMqtt(); }
  }

  // LoRa RX
  if (rxPending) { rxPending = false; processPacket(); }

  // LED blink matching sender cadence
  unsigned long half = (unsigned long)(clampBlink(lastBlinkMs) / 2);
  if (half < 40) half = 40;
  if (millis() - rxLedTimer >= half) {
    rxLedTimer = millis();
    rxLedOn = !rxLedOn;
    rxLedSet(rxLedOn ? 255 : 0);
  }

  // Periodic screen refresh
  static unsigned long lastScreen = 0;
  if (millis() - lastScreen > 2000) { lastScreen = millis(); oledDashboard(); }

  delay(10);
}
