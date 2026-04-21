// ---------------------------------------------------------------------------
//  Sender Node — LoRa IoT with AI-driven LED cadence
//  Hardware: LilyGO T-Beam S3 Supreme (ESP32-S3 / SX1262)
//  Reads a potentiometer, transmits over LoRa, receives AI decision
// ---------------------------------------------------------------------------

#include <RadioLib.h>
#include <ArduinoJson.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <XPowersLib.h>

// --- Hardware mapping ---
#define ADC_PIN       2
#define LED_PIN       3
#define BTN_PIN       0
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

// --- Radio parameters (must match receiver) ---
#define RF_FREQ       868.0
#define RF_BW         125.0
#define RF_SF         10
#define RF_CR         7
#define RF_SYNC       0x67
#define RF_PWR        17
#define RF_PREAM      16
#define TCXO_VOLT     1.8

// --- Timing ---
#define RESPONSE_WAIT_MS    45000
#define RESULT_SHOW_MS      8000
#define SCREEN_INTERVAL_MS  250
#define SMOOTHING           0.12f

// --- LED PWM setup (ESP32 core v2/v3 compat) ---
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
  #define pwmInit()    ledcAttach(LED_PIN, 5000, 8)
  #define pwmSet(d)    ledcWrite(LED_PIN, (d))
#else
  #define pwmInit()    do { ledcSetup(0, 5000, 8); ledcAttachPin(LED_PIN, 0); } while(0)
  #define pwmSet(d)    ledcWrite(0, (d))
#endif

// --- Peripherals ---
SPIClass hspi(HSPI);
SX1262 lora = new Module(SX_NSS, SX_IRQ, SX_RST, SX_BUSY, hspi);
U8G2_SH1106_128X64_NONAME_F_HW_I2C screen(U8G2_R0, U8X8_PIN_NONE);
XPowersAXP2101 power;

// --- Runtime state ---
volatile bool rxPending   = false;
float smoothedADC         = 0;
uint32_t seqNum           = 0;
String   aiText           = "";
int      blinkPeriod      = 900;
int      lastRSSI         = 0;
float    lastSNR          = 0;
bool     waitingForReply  = false;
unsigned long sentAt      = 0;
unsigned long replyShowAt = 0;
bool     radioReady       = false;
int      prevDisplayVal   = -999;
bool     toggleState      = false;
unsigned long lastToggle  = 0;

IRAM_ATTR void onDio1() { rxPending = true; }

// --- Power management ---
void setupPower() {
  if (!power.init(Wire1, AXP2101_SLAVE_ADDRESS, I2C1_SDA, I2C1_SCL)) {
    Serial.println(F("PMU: not found"));
    return;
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

// --- Radio init ---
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

int clampBlink(int v) { return constrain(v, 80, 1400); }

// --------------- OLED helpers ---------------

void oledSplash() {
  screen.clearBuffer();
  screen.setFont(u8g2_font_5x7_tf);
  screen.drawStr(10, 20, "SENDER NODE");
  screen.drawStr(10, 34, "Pot -> LoRa -> AI");
  screen.drawStr(10, 48, "Press BTN to send");
  screen.sendBuffer();
  delay(2000);
}

void oledTwoLines(const char* a, const char* b) {
  screen.clearBuffer();
  screen.setFont(u8g2_font_5x7_tf);
  screen.drawStr(0, 20, a);
  screen.drawStr(0, 38, b);
  screen.sendBuffer();
}

void oledPotView(int val) {
  if (abs(val - prevDisplayVal) < 15) return;
  prevDisplayVal = val;
  int pct = map(val, 0, 4095, 0, 100);
  char line[48];
  screen.clearBuffer();
  screen.setFont(u8g2_font_5x7_tf);
  screen.drawStr(0, 10, "-- SENDER --");
  snprintf(line, sizeof(line), "Value: %d (%d%%)", val, pct);
  screen.drawStr(0, 24, line);
  snprintf(line, sizeof(line), "Blink: %d ms", blinkPeriod);
  screen.drawStr(0, 38, line);
  snprintf(line, sizeof(line), "Seq: #%lu", seqNum);
  screen.drawStr(0, 52, line);
  if (lastRSSI != 0) {
    snprintf(line, sizeof(line), "RSSI: %d", lastRSSI);
    screen.drawStr(0, 64, line);
  } else {
    screen.drawStr(0, 64, "BTN -> transmit");
  }
  screen.sendBuffer();
}

void oledAIResponse(int val) {
  screen.clearBuffer();
  screen.setFont(u8g2_font_5x7_tf);
  screen.drawStr(0, 8, "AI RESPONSE");
  char hdr[48];
  snprintf(hdr, sizeof(hdr), "Val:%d  Blink:%dms", val, blinkPeriod);
  screen.drawStr(0, 18, hdr);

  // Word-wrap the AI text into remaining lines
  const char* src = aiText.c_str();
  int y = 30;
  while (*src && y <= 56) {
    const char* start = src;
    const char* brk = NULL;
    const char* cur = src;
    while (*cur && *cur != '\n') {
      char tmp[128];
      int span = (int)(cur + 1 - start);
      if (span < (int)sizeof(tmp)) {
        memcpy(tmp, start, span); tmp[span] = 0;
        if (screen.getUTF8Width(tmp) > 128) break;
      }
      if (*cur == ' ') brk = cur;
      cur++;
    }
    const char* end;
    if (*cur == 0 || *cur == '\n') { end = cur; src = (*cur == '\n') ? cur + 1 : cur; }
    else if (brk && brk > start)   { end = brk; src = brk + 1; }
    else                           { end = cur; src = cur; }
    int n = (int)(end - start);
    char row[128];
    if (n >= (int)sizeof(row)) n = sizeof(row) - 1;
    memcpy(row, start, n); row[n] = 0;
    screen.drawStr(0, y, row);
    y += 9;
  }
  if (lastRSSI != 0) {
    snprintf(hdr, sizeof(hdr), "RSSI:%d", lastRSSI);
    screen.drawStr(0, 64, hdr);
  }
  screen.sendBuffer();
}

// --------------- LoRa TX / RX ---------------

void transmitReading(int val) {
  if (!radioReady) return;
  seqNum++;
  int pct = map(val, 0, 4095, 0, 100);

  JsonDocument j;
  j["n"]   = seqNum;
  j["raw"] = val;
  j["prc"] = pct;
  String buf;
  serializeJson(j, buf);

  Serial.printf("[TX] #%lu val=%d (%d%%)\n", seqNum, val, pct);
  oledTwoLines("Sending...", ("Val: " + String(val)).c_str());

  int s = lora.transmit(buf);
  rxPending = false;
  if (s == RADIOLIB_ERR_NONE) {
    Serial.println(F("[TX] OK, waiting for AI..."));
    waitingForReply = true;
    sentAt = millis();
    oledTwoLines("Sent OK", "Waiting AI...");
  } else {
    Serial.printf("[TX] err %d\n", s);
    oledTwoLines("TX Error", ("Code " + String(s)).c_str());
  }
  lora.startReceive();
}

void handleIncoming() {
  String raw;
  int s = lora.readData(raw);
  if (s != RADIOLIB_ERR_NONE) { Serial.printf("[RX] err %d\n", s); lora.startReceive(); return; }

  lastRSSI = lora.getRSSI();
  lastSNR  = lora.getSNR();
  Serial.println("[RX] " + raw);
  Serial.printf("[RX] RSSI=%d SNR=%.1f\n", lastRSSI, lastSNR);

  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, raw);
  if (!e && doc.containsKey("msg") && doc.containsKey("blink_ms")) {
    aiText      = doc["msg"].as<String>();
    blinkPeriod = clampBlink(doc["blink_ms"] | blinkPeriod);
  } else {
    int a = raw.indexOf('{'), b = raw.lastIndexOf('}');
    if (a >= 0 && b > a) {
      JsonDocument d2;
      if (deserializeJson(d2, raw.substring(a, b + 1)) == DeserializationError::Ok) {
        aiText      = d2["msg"] | "?";
        blinkPeriod = clampBlink(d2["blink_ms"] | blinkPeriod);
      } else {
        aiText = raw.substring(0, 80);
        blinkPeriod = clampBlink(map((int)smoothedADC, 0, 4095, 1200, 120));
      }
    } else {
      aiText = raw.substring(0, 80);
      blinkPeriod = clampBlink(map((int)smoothedADC, 0, 4095, 1200, 120));
    }
  }

  Serial.println("[RX] AI: " + aiText);
  Serial.printf("[RX] period: %d ms\n", blinkPeriod);

  waitingForReply = false;
  replyShowAt     = millis();
  prevDisplayVal  = -999;
  oledAIResponse((int)smoothedADC);
  lora.startReceive();
}

// --------------- LED blink ---------------

void tickLED() {
  unsigned long half = (unsigned long)(clampBlink(blinkPeriod) / 2);
  if (half < 40) half = 40;
  if (millis() - lastToggle >= half) {
    lastToggle = millis();
    toggleState = !toggleState;
    pwmSet(toggleState ? 255 : 0);
  }
}

// ===================== SETUP & LOOP =====================

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println(F("\n--- Sender Node ---\n"));

  Wire.begin(I2C0_SDA, I2C0_SCL);
  Wire1.begin(I2C1_SDA, I2C1_SCL);
  setupPower();

  screen.begin();
  screen.enableUTF8Print();
  screen.setContrast(220);
  oledSplash();

  pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(ADC_PIN, INPUT);
  analogReadResolution(12);
  pwmInit();
  pwmSet(0);

  setupRadio();
  smoothedADC = analogRead(ADC_PIN);
  oledTwoLines("Ready", "Press button");
  delay(1000);
}

void loop() {
  // Smooth ADC
  int raw = analogRead(ADC_PIN);
  smoothedADC += SMOOTHING * (raw - smoothedADC);
  int val = (int)smoothedADC;

  // Check LoRa RX
  if (rxPending) { rxPending = false; handleIncoming(); }

  // Button press (falling edge, debounced)
  static bool prevBtn = HIGH;
  bool btn = digitalRead(BTN_PIN);
  if (prevBtn == HIGH && btn == LOW && !waitingForReply) {
    delay(50);
    transmitReading(val);
  }
  prevBtn = btn;

  // RX timeout
  if (waitingForReply && millis() - sentAt > RESPONSE_WAIT_MS) {
    Serial.println(F("[RX] timeout"));
    waitingForReply = false;
    oledTwoLines("Timeout!", "No reply");
    delay(2000);
    prevDisplayVal = -999;
    lora.startReceive();
  }

  // Display
  if (!waitingForReply) {
    if (replyShowAt > 0 && millis() - replyShowAt < RESULT_SHOW_MS) {
      oledAIResponse(val);
    } else {
      replyShowAt = 0;
      static unsigned long lastRefresh = 0;
      if (millis() - lastRefresh > SCREEN_INTERVAL_MS) {
        lastRefresh = millis();
        oledPotView(val);
      }
    }
  }

  tickLED();
  delay(10);
}
