#include <Wire.h>
#include <SPI.h>
#include <DHT.h>
#include <Adafruit_VEML7700.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <time.h>
#include <math.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <driver/gpio.h>

// ============================================================================
// Pin Definitions — ESP32-WROOM-32 (30-pin DevKit V1)
// Avoids strapping pins (GPIO 2, 12, 15) and UART0 (GPIO 1, 3)
// ============================================================================

// 2.4" TFT ST7789 (320x240 Landscape, Hardware VSPI — Right side of board)
#define TFT_SCK_PIN   18   // SCL / SCK
#define TFT_MOSI_PIN  23   // SDA / MOSI
#define TFT_CS_PIN     5   // CS  (set to -1 if your display has no CS pin)
#define TFT_DC_PIN    16   // DC / RS / A0
#define TFT_RST_PIN   17   // RES / RST
#define TFT_BLK_PIN   19   // BLK / BL (backlight; or wire BLK directly to 3.3V)

// VEML7700 Light Sensor (Hardware I2C — Right side of board)
#define I2C_SDA_PIN   21   // SDA
#define I2C_SCL_PIN   22   // SCL

// Sensors on Left side of board
#define MOISTURE_PIN  34   // Capacitive Soil Moisture v2.0 AOUT (ADC1_CH6, Wi-Fi safe)
#define BATTERY_PIN   35   // Optional TP4056 battery monitor via 100k+100k divider (ADC1_CH7)
#define TOUCH_PIN     33   // Capacitive Touch Sensor (TTP223) I/O / SIG pin
#define DHT_PIN       27   // DHT22 DATA
#define DHT_TYPE      DHT22
#define HX711_DT_PIN  25   // HX711 DT / DOUT
#define HX711_SCK_PIN 26   // HX711 SCK / CLK

// ============================================================================
// Calibration & Options
// ============================================================================

// Capacitive Soil Moisture Sensor v2.0 (12-bit ADC: 0-4095)
// Watch "Raw" in Info Panel / Serial Monitor and update:
//   - Dry in air      -> DRY_VALUE
//   - Dipped in water -> WET_VALUE
const int DRY_VALUE = 2800;
const int WET_VALUE = 1200;

// HX711 5kg Load Cell calibration factor (~400 to 450 counts/gram)
// Calibrate via Serial Monitor ("c <grams>") and paste your value here
float calibrationFactor = 420.0f;

// Set to true ONLY if you wired a 100k + 100k voltage divider from TP4056 OUT+ to GPIO 35
#define ENABLE_BATTERY_MONITOR false
const float BATTERY_DIVIDER_RATIO = 2.0f;

// Touch sensor settings (standard TTP223 outputs HIGH when touched)
#define TOUCH_ACTIVE_STATE   HIGH
const unsigned long TOUCH_DEBOUNCE_MS   = 40;
const unsigned long TOUCH_LONG_PRESS_MS = 1500; // Hold 1.5s-5s and release -> Tare HX711 scale
const unsigned long TOUCH_WIFI_HOLD_MS  = 5000; // Hold >= 5.0s -> Open Wi-Fi Setup Captive Portal

// Auto-trigger "Getting Watered" face when soil moisture jumps by >= this %
const int WATERING_MOISTURE_JUMP = 6;
const unsigned long WATERED_ANIM_DURATION_MS = 6000;

// Moisture % thresholds for "Almost Dead / Needs Water" face (with 5% hysteresis)
const int THIRSTY_MOISTURE_THRESHOLD = 25; // Below 25% -> almost dead / needs water
const int THIRSTY_RECOVER_THRESHOLD  = 30; // Above 30% -> recovers back to Idle

// Auto-return & Sleep buffer timers (adjust to your liking!)
const unsigned long INFO_TIMEOUT_MS      = 30000; // Info Panel -> Face after 30s
const unsigned long SLEEP_TIMEOUT_MS     = 60000; // Go to sleep after 1 min of inactivity
const uint64_t      SLEEP_WATER_CHECK_US = 2000000ULL; // Check soil moisture every 2s during sleep

// Sensor polling intervals
const unsigned long SENSOR_POLL_MS = 2500; // DHT22 requires >= 2000 ms
const unsigned long INFO_REDRAW_MS = 1000; // Refresh Info Panel every 1s

// ============================================================================
// Wi-Fi & Firebase Sync (Soilmate Web App — Auto Pot ID + Captive Portal)
// ============================================================================
// Set to false to run completely offline (disables Wi-Fi & Firebase uploads)
#define ENABLE_FIREBASE_SYNC true

// Firebase Realtime Database URL (must match src/firebase.js, no trailing "/")
const char* DATABASE_URL  = "https://soilmate-ae58d-default-rtdb.asia-southeast1.firebasedatabase.app";

// Sync intervals, Captive Portal timeout & NTP timezone (Malaysia = UTC+8)
const unsigned long WIFI_UPLOAD_INTERVAL_MS  = 10000;        // Upload latest reading every 10s while awake
const unsigned long WIFI_HISTORY_INTERVAL_MS = 300000;       // Save a history point every 5 min
const uint64_t      SLEEP_UPLOAD_INTERVAL_US = 300000000ULL; // Wake silently every 5 min during sleep to upload
const unsigned long WIFI_CONNECT_TIMEOUT_MS  = 15000;        // Max wait to join Wi-Fi
const unsigned long WIFI_RETRY_BACKOFF_MS    = 30000;        // Wait before retrying failed Wi-Fi while awake
const unsigned long WIFI_PORTAL_TIMEOUT_MS   = 300000;       // Exit Wi-Fi setup portal after 5 min idle
const long          GMT_OFFSET_SEC           = 8 * 3600;     // Asia/Kuala_Lumpur (UTC+8)
const time_t        MIN_VALID_TIME           = 1700000000;   // Lower means NTP clock is not synced yet

// ============================================================================
// Display & Strip Buffer Setup (320x240 Landscape, Zero-Flicker)
// ============================================================================
const int SCREEN_W = 320;
const int SCREEN_H = 240;
const int STRIP_H  = 60; // 4 strips of 320x60 (~37.5 KB RAM)

// Face Colors (RGB565)
const uint16_t COL_BLACK       = 0x0000;
const uint16_t COL_WHITE       = 0xFFFF;
const uint16_t COL_EYE_MAIN    = 0x07F6; // Glowing mint-cyan (#00FFB0)
const uint16_t COL_EYE_WATER   = 0x27FF; // Bright aqua glow when watered
const uint16_t COL_EYE_THIRSTY = 0xFB44; // Parched warm amber-orange when almost dead
const uint16_t COL_LEAF_DARK   = 0x15A6; // Rich plant green
const uint16_t COL_LEAF_MAIN   = 0x27E8; // Bright sprout green
const uint16_t COL_LEAF_SHINE  = 0xBFFA; // Soft mint leaf highlight
const uint16_t COL_STEM_WILT   = 0x5A22; // Dry wilted olive-brown stem
const uint16_t COL_LEAF_WILT   = 0x9BC4; // Wilted dry yellow-olive leaf
const uint16_t COL_LEAF_WILT_HI= 0xCDD0; // Pale dry leaf highlight
const uint16_t COL_SOIL_CRACK  = 0x51A1; // Dark single-tone dry earth brown for cracks
const uint16_t COL_DIRT_GRAD   = 0x28A0; // Subtle dark dried dirt gradient rising from bottom
const uint16_t COL_BLUSH       = 0xF993; // Rosy pink cheek blush
const uint16_t COL_DROP_MAIN   = 0x06DF; // Cyan-blue water droplet
const uint16_t COL_DROP_LIGHT  = 0x9FFF; // Pale icy splash highlight
const uint16_t COL_SPARKLE     = 0xFFE8; // Warm yellow sparkle
const uint16_t COL_BUG_BODY    = 0xFFE0; // Bright yellow flying bug / firefly
const uint16_t COL_BUG_WING    = 0xBFFF; // Translucent icy-white bug wing
const uint16_t COL_LADYBUG_RED = 0xF882; // Vivid red ladybug shell
const uint16_t COL_LADYBUG_LEG = 0x632C; // Subtle dark gray head/legs visible on black

// Info Panel Colors (RGB565)
const uint16_t COL_INFO_BG     = 0x10A2;
const uint16_t COL_CARD_BG     = 0x2124;
const uint16_t COL_CARD_BORDER = 0x4228;
const uint16_t COL_HEADER      = 0x0320;
const uint16_t COL_LABEL       = 0xBDF7;
const uint16_t COL_ORANGE      = 0xFD20;

// ============================================================================
// Built-in HX711 Driver (Channel A, Gain 128) — No external library conflicts
// ============================================================================
portMUX_TYPE hx711Mux = portMUX_INITIALIZER_UNLOCKED;

class LoadCellHX711 {
  private:
    uint8_t dtPin = 0;
    uint8_t sckPin = 0;
    long offset = 0;
    float scaleFactor = 1.0f;

  public:
    void begin(uint8_t dt, uint8_t sck) {
      dtPin = dt;
      sckPin = sck;
      pinMode(sckPin, OUTPUT);
      pinMode(dtPin, INPUT_PULLUP); // Pulls HIGH if unplugged so it reports Error instead of fake 0.0g
      digitalWrite(sckPin, LOW);
    }

    bool isReady() const {
      return digitalRead(dtPin) == LOW;
    }

    bool waitReady(unsigned long timeoutMs = 500) {
      unsigned long start = millis();
      while (!isReady()) {
        if (millis() - start >= timeoutMs) return false;
        delay(1);
      }
      return true;
    }

    long readRaw() {
      uint32_t raw = 0;
      for (int i = 0; i < 24; i++) {
        // Keep SCK HIGH < 60 us so FreeRTOS/Wi-Fi never triggers HX711 power-down
        portENTER_CRITICAL(&hx711Mux);
        digitalWrite(sckPin, HIGH);
        delayMicroseconds(2);
        raw = (raw << 1) | (digitalRead(dtPin) ? 1UL : 0UL);
        digitalWrite(sckPin, LOW);
        portEXIT_CRITICAL(&hx711Mux);
        delayMicroseconds(2);
      }

      // 25th pulse selects Channel A, Gain 128 for next conversion
      portENTER_CRITICAL(&hx711Mux);
      digitalWrite(sckPin, HIGH);
      delayMicroseconds(2);
      digitalWrite(sckPin, LOW);
      portEXIT_CRITICAL(&hx711Mux);
      delayMicroseconds(2);

      // Sign-extend 24-bit two's complement to 32-bit signed integer
      if (raw & 0x800000UL) {
        raw |= 0xFF000000UL;
      }
      return static_cast<long>(static_cast<int32_t>(raw));
    }

    bool readAverage(long &outAvg, int times = 5, unsigned long timeoutMs = 500) {
      long long sum = 0;
      for (int i = 0; i < times; i++) {
        if (!waitReady(timeoutMs)) return false;
        sum += readRaw();
      }
      outAvg = static_cast<long>(sum / times);
      return true;
    }

    bool tare(int times = 15) {
      long avg = 0;
      if (!readAverage(avg, times, 1000)) return false;
      offset = avg;
      return true;
    }

    void setScale(float s) {
      if (s != 0.0f) scaleFactor = s;
    }

    // Power-down HX711 (< 1 uA) while ESP32 sleeps, keeping offset & scale intact
    void powerDown() {
      digitalWrite(sckPin, HIGH);
      delayMicroseconds(80);
    }

    void powerUp() {
      digitalWrite(sckPin, LOW);
    }

    float getScale() const { return scaleFactor; }
    long getOffset() const { return offset; }
};

// ============================================================================
// Screen View, Face Animation & Sensor State
// ============================================================================
enum ScreenView {
  VIEW_FACE,   // Default: Robot-Pet Potted Plant Face
  VIEW_INFO    // Tap touch sensor: 320x240 Sensor Info Panel
};

enum FaceState {
  FACE_IDLE,
  FACE_WATERED,
  FACE_THIRSTY
};

enum IdleMood {
  MOOD_NORMAL,
  MOOD_CURIOUS,
  MOOD_CONTENT
};

enum IdleEvent {
  EVENT_NONE,
  EVENT_BUG,      // Glowing yellow bug/bee flies by in a playful loop
  EVENT_LADYBUG   // Red ladybug crawls across the bottom & pauses
};

struct SensorData {
  bool dhtOk = false;
  float tempC = 0.0f;
  float humidity = 0.0f;

  int moistureRaw = 0;
  int moisturePercent = 0;

  bool luxOk = false;
  float lux = 0.0f;

  bool weightOk = false;
  long weightRaw = 0;
  float weightGrams = 0.0f;

  bool batteryOk = false;
  float batteryVolts = 0.0f;
  int batteryPercent = 0;
};

struct WaterDrop {
  float x, y, speed, radius;
  bool active;
};

struct Splash {
  float x, y, vx, vy, life;
  uint16_t color;
};

// Global Hardware Objects
DHT dht(DHT_PIN, DHT_TYPE);
Adafruit_VEML7700 veml;
LoadCellHX711 scale;
Adafruit_ST7789 tft(TFT_CS_PIN, TFT_DC_PIN, TFT_RST_PIN);
GFXcanvas16 canvas(SCREEN_W, STRIP_H);

bool vemlInitialized = false;
SensorData data;

// Thread-safe snapshot & state for Core-0 Wi-Fi / Firebase uploader
struct UploadSnapshot {
  int   moisturePercent = 0;
  bool  dhtOk = false;
  float tempC = 0.0f;
  float humidity = 0.0f;
  bool  luxOk = false;
  float lux = 0.0f;
  bool  weightOk = false;
  float weightGrams = 0.0f;
  bool  batteryOk = false;
  int   batteryPercent = 0;
  bool  valid = false;
};

portMUX_TYPE syncMux = portMUX_INITIALIZER_UNLOCKED;
UploadSnapshot sharedSnapshot;
TaskHandle_t firebaseTaskHandle = nullptr;
volatile bool wifiConnected = false;
volatile bool syncRequestPause = false;
volatile bool syncPaused = true;
volatile bool forceImmediateUpload = false;
volatile int64_t lastUploadUs = 0;
volatile int64_t lastHistoryUs = 0;

// Unique hardware identity & NVS-persisted Wi-Fi / Pairing PIN
String potId;     // e.g. "SM-A4F2C8" (derived from ESP32 eFuse MAC)
String apSsid;    // e.g. "Soilmate-A4F2C8"
String pairPin;   // 6-digit pairing PIN stored in NVS flash
String wifiSsid;  // Saved 2.4 GHz Wi-Fi SSID (configured via Captive Portal)
String wifiPass;  // Saved Wi-Fi password

// Touch hold UI state
bool tareHintShown = false;
bool wifiHoldHandled = false;

// View & Timing State
ScreenView currentView = VIEW_FACE; // Default to the cute face!
FaceState faceState = FACE_IDLE;
bool manualFaceOverride = false;    // Set true when forced via Serial ('i'/'w'/'d')
bool wateredAutoReturn = false;
unsigned long wateredStartTime = 0;
unsigned long infoViewStartTime = 0;
unsigned long lastActivityTime = 0;
unsigned long lastSensorPoll = 0;
unsigned long lastInfoRedraw = 0;
int lastBaselineMoisture = -1;

// Non-blocking rolling average buffers (keeps face animation silky smooth!)
const int ROLLING_N = 5;
long weightBuf[ROLLING_N] = {0};
int weightBufIdx = 0;
int weightBufCount = 0;
unsigned long lastHx711SampleTime = 0;

int moistBuf[ROLLING_N] = {0};
int moistBufIdx = 0;
int moistBufCount = 0;

// Idle Eye & Blink State
float gazeX = 0.0f, gazeY = 0.0f;
float targetGazeX = 0.0f, targetGazeY = 0.0f;
unsigned long nextGazeChange = 0;

float blinkAmount = 0.0f;
bool isBlinking = false;
unsigned long blinkStartTime = 0;
unsigned long nextBlinkTime = 2000;
int blinksRemaining = 0;

IdleMood idleMood = MOOD_NORMAL;
unsigned long idleMoodEnd = 0;
unsigned long nextIdleMood = 7000;

// Occasional Idle Visitor Events (flying bug, crawling ladybug)
IdleEvent idleEvent = EVENT_NONE;
unsigned long idleEventStart = 0;
unsigned long nextIdleEvent = 10000;
int idleEventDir = 1; // +1 = left->right, -1 = right->left
float bugX = -30.0f, bugY = 80.0f;
float ladybugX = -30.0f, ladybugY = 224.0f;
bool ladybugPaused = false;

// Watered Particles & Smooth Transition State
const int NUM_DROPS = 9;
const int NUM_SPLASHES = 18;
WaterDrop drops[NUM_DROPS];
Splash splashes[NUM_SPLASHES];

float waterBlendLinear   = 0.0f; // 0.0 = Idle, 1.0 = Getting Watered
float thirstyBlendLinear = 0.0f; // 0.0 = Healthy, 1.0 = Almost Dead / Needs Water
float contentBlendLinear = 0.0f; // Smooth idle happy-squint micro-mood
unsigned long lastAnimFrameTime = 0;

// Touch Sensor Debounce & Short/Long Press State
bool touchActive = false;
bool longPressHandled = false;
unsigned long touchStartTime = 0;
unsigned long lastTouchDebounce = 0;
int lastRawTouchState = (TOUCH_ACTIVE_STATE == HIGH) ? LOW : HIGH;
int stableTouchState  = (TOUCH_ACTIVE_STATE == HIGH) ? LOW : HIGH;

// ============================================================================
// Face Drawing Helpers (Mouthless 320x240 Landscape Robot-Pet Plant)
// ============================================================================
float smoothStep(float x) {
  x = constrain(x, 0.0f, 1.0f);
  return x * x * (3.0f - 2.0f * x);
}

uint16_t lerpColor565(uint16_t c1, uint16_t c2, float t) {
  t = constrain(t, 0.0f, 1.0f);
  int r1 = (c1 >> 11) & 0x1F, g1 = (c1 >> 5) & 0x3F, b1 = c1 & 0x1F;
  int r2 = (c2 >> 11) & 0x1F, g2 = (c2 >> 5) & 0x3F, b2 = c2 & 0x1F;
  int r = r1 + (int)((r2 - r1) * t);
  int g = g1 + (int)((g2 - g1) * t);
  int b = b1 + (int)((b2 - b1) * t);
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

void drawLeaf(Adafruit_GFX &g, int yOff, float x0, float y0, float ang, float len, float wid,
              float archDir, uint16_t color, uint16_t highlight) {
  const int steps = 12;
  float ca = cosf(ang);
  float sa = sinf(ang);
  for (int i = 0; i <= steps; i++) {
    float t = (float)i / steps;
    float r = wid * sinf(t * 3.14159f) * (1.0f - 0.15f * t);
    float along = t * len;
    float arch = -archDir * sinf(t * 3.14159f) * (wid * 0.28f);
    int px = (int)(x0 + along * ca - arch * sa);
    int py = (int)(y0 + along * sa + arch * ca) - yOff;
    int ri = max(1, (int)r);
    g.fillCircle(px, py, ri, color);
  }
  float ht = 0.45f;
  int hx = (int)(x0 + ht * len * ca);
  int hy = (int)(y0 + ht * len * sa) - 2 - yOff;
  g.fillCircle(hx, hy, max(1, (int)(wid * 0.25f)), highlight);
}

void drawSprout(Adafruit_GFX &g, int yOff, float cx, float baseY, float sway, float perkiness, float wilt) {
  uint16_t stemCol  = lerpColor565(COL_LEAF_DARK,  COL_STEM_WILT,    wilt);
  uint16_t leafCol  = lerpColor565(COL_LEAF_MAIN,  COL_LEAF_WILT,    wilt);
  uint16_t shineCol = lerpColor565(COL_LEAF_SHINE, COL_LEAF_WILT_HI, wilt);

  float stemH = 16.0f + perkiness * 4.0f - wilt * 5.0f;
  float slumpX = wilt * 6.5f;

  for (int i = 0; i <= 10; i++) {
    float t = (float)i / 10.0f;
    float sx = cx + sinf(t * 1.4f) * (sway * 4.5f + slumpX);
    float sy = baseY - t * stemH;
    g.fillCircle((int)sx, (int)sy - yOff, 3, stemCol);
  }
  float tipX = cx + sinf(1.4f) * (sway * 4.5f + slumpX);
  float tipY = baseY - stemH;

  // Leaves perk upward when watered, droop limply downward when wilted/thirsty
  float spread  = 0.35f + perkiness * 0.22f - wilt * 0.92f;
  float leafLen = 22.0f + perkiness * 4.0f - wilt * 3.0f;
  float leafWid = 7.5f  + perkiness * 1.2f - wilt * 1.3f;

  drawLeaf(g, yOff, tipX - 1, tipY + 1, -3.14159f + spread + sway * 0.12f,
           leafLen, leafWid, -1.0f, leafCol, shineCol);
  drawLeaf(g, yOff, tipX + 1, tipY + 1, -spread + sway * 0.12f,
           leafLen, leafWid,  1.0f, leafCol, shineCol);
}

void drawRobotEye(Adafruit_GFX &g, int yOff, int cx, int cy, int w, int h,
                  float blink, float gx, float gy, uint16_t color) {
  int curH = (int)(h * (1.0f - blink * 0.92f));
  if (curH < 6) curH = 6;
  int r = min(22, min(w, curH) / 2);
  g.fillRoundRect(cx - w / 2, cy - curH / 2 - yOff, w, curH, r, color);

  if (curH > 26) {
    int shineX = cx - w / 4 + (int)(gx * 0.25f);
    int shineY = cy - curH / 4 + (int)(gy * 0.25f) - yOff;
    g.fillCircle(shineX, shineY, 6, COL_WHITE);
    g.fillCircle(shineX + 10, shineY + 7, 3, COL_WHITE);
  }
}

void drawHappyArcEye(Adafruit_GFX &g, int yOff, int cx, int cy, int radius, int thickness, uint16_t color) {
  g.fillCircle(cx, cy - yOff, radius, color);
  g.fillCircle(cx, cy + 5 - yOff, radius - thickness, COL_BLACK);
  g.fillRect(cx - radius - 2, cy + 4 - yOff, radius * 2 + 4, radius + 6, COL_BLACK);
  int capR = thickness / 2;
  int capOffset = radius - capR;
  g.fillCircle(cx - capOffset, cy + 4 - yOff, capR, color);
  g.fillCircle(cx + capOffset, cy + 4 - yOff, capR, color);
}

// Draws rounded glowing dizzy/almost-dead X eye
void drawDeadXEye(Adafruit_GFX &g, int yOff, int cx, int cy, int halfSize, int radius, uint16_t color) {
  const int steps = 9;
  for (int i = -steps; i <= steps; i++) {
    float f = (float)i / steps;
    int dx = (int)(f * halfSize);
    int dy = (int)(f * halfSize);
    g.fillCircle(cx + dx, cy + dy - yOff, radius, color);
    g.fillCircle(cx + dx, cy - dy - yOff, radius, color);
  }
}

// Draws a bold, single-color tapering brown crack segment that smoothly grows 0 -> 1
void drawCrackSegment(Adafruit_GFX &g, int yOff, int x0, int y0, int x1, int y1,
                      uint16_t color, float rStart, float rEnd, float progress) {
  if (progress <= 0.0f) return;
  if (progress > 1.0f) progress = 1.0f;

  // Quick strip culling
  int minY = min(y0, y1) - 6;
  int maxY = max(y0, y1) + 6;
  if (maxY < yOff || minY > yOff + STRIP_H) return;

  const int steps = 10;
  for (int i = 0; i <= steps; i++) {
    float t = ((float)i / steps) * progress;
    int px = x0 + (int)((x1 - x0) * t);
    int py = y0 + (int)((y1 - y0) * t) - yOff;
    float rf = rStart + (rEnd - rStart) * t;
    int rMain = max(1, (int)(rf + 0.5f));
    g.fillCircle(px, py, rMain, color);
  }
}

// Helper to map overall growth (0..1) into a sub-range [start..end]
float segProgress(float alpha, float startA, float endA) {
  return constrain((alpha - startA) / (endA - startA), 0.0f, 1.0f);
}

// Draws a subtle dark dried-dirt gradient rising from below + 4 unique single-color dark brown cracks
// (1 from each side edge, 1 protruding upward from the bottom line per side) — Strips 2..3: y = 120..239
void drawDryGround(Adafruit_GFX &g, int yOff, float alpha) {
  if (alpha <= 0.05f) return;

  // 1. Subtle dark dried-dirt gradient rising higher up (y = 239 up to y = 132)
  const int gradTop = 132;
  const int gradH   = SCREEN_H - gradTop;
  int yStart = max(gradTop, yOff);
  int yEnd   = min(SCREEN_H, yOff + STRIP_H);
  for (int y = yStart; y < yEnd; y++) {
    float p = (float)(y - gradTop) / (float)(gradH - 1);
    float intensity = p * p * alpha; // Gentle quadratic fade into pure black
    if (intensity > 0.01f) {
      uint16_t rowCol = lerpColor565(COL_BLACK, COL_DIRT_GRAD, intensity);
      g.drawFastHLine(0, y - yOff, SCREEN_W, rowCol);
    }
  }

  // 2. Single-color dark brown drought cracks
  uint16_t crackCol = lerpColor565(COL_BLACK, COL_SOIL_CRACK, alpha);

  float p1 = segProgress(alpha, 0.00f, 0.45f);
  float p2 = segProgress(alpha, 0.30f, 0.75f);
  float p3 = segProgress(alpha, 0.55f, 1.00f);

  // --- 4 Unique, Asymmetric Dark Brown Cracks ---
  // Crack 1: Upper-left side wall (high, zig-up then drop + short downward spur)
  drawCrackSegment(g, yOff, 0,  152, 20, 146, crackCol, 3.4f, 2.5f, p1);
  drawCrackSegment(g, yOff, 20, 146, 36, 159, crackCol, 2.5f, 1.6f, p2);
  drawCrackSegment(g, yOff, 36, 159, 50, 156, crackCol, 1.6f, 0.9f, p3);
  drawCrackSegment(g, yOff, 20, 146, 28, 165, crackCol, 1.8f, 0.9f, p2);

  // Crack 2: Bottom-left floor (tall crooked bolt leaning right + high left twig)
  drawCrackSegment(g, yOff, 64, 239, 76, 224, crackCol, 3.6f, 2.6f, p1);
  drawCrackSegment(g, yOff, 76, 224, 68, 208, crackCol, 2.6f, 1.7f, p2);
  drawCrackSegment(g, yOff, 68, 208, 84, 194, crackCol, 1.7f, 0.9f, p3);
  drawCrackSegment(g, yOff, 68, 208, 52, 203, crackCol, 1.6f, 0.9f, p3);

  // Crack 3: Lower-right side wall (lower, long jagged reach + sharp upward fork)
  drawCrackSegment(g, yOff, 319, 186, 296, 194, crackCol, 3.6f, 2.5f, p1);
  drawCrackSegment(g, yOff, 296, 194, 278, 182, crackCol, 2.5f, 1.6f, p2);
  drawCrackSegment(g, yOff, 278, 182, 260, 190, crackCol, 1.6f, 0.9f, p3);
  drawCrackSegment(g, yOff, 296, 194, 285, 174, crackCol, 2.0f, 1.0f, p2);

  // Crack 4: Bottom-right floor (compact wide-branching Y-crack toward center)
  drawCrackSegment(g, yOff, 228, 239, 219, 222, crackCol, 3.6f, 2.5f, p1);
  drawCrackSegment(g, yOff, 219, 222, 232, 207, crackCol, 2.3f, 1.4f, p2);
  drawCrackSegment(g, yOff, 232, 207, 244, 201, crackCol, 1.4f, 0.9f, p3);
  drawCrackSegment(g, yOff, 219, 222, 202, 217, crackCol, 2.3f, 1.5f, p2);
  drawCrackSegment(g, yOff, 202, 217, 192, 223, crackCol, 1.5f, 0.9f, p3);
}

void drawBlush(Adafruit_GFX &g, int yOff, int lx, int rx, int y, float alpha) {
  if (alpha <= 0.05f) return;
  uint16_t col = lerpColor565(COL_BLACK, COL_BLUSH, alpha);
  int w = max(6, (int)(30.0f * alpha));
  int h = max(4, (int)(14.0f * alpha));
  int r = h / 2;
  g.fillRoundRect(lx - w / 2, y - h / 2 - yOff, w, h, r, col);
  g.fillRoundRect(rx - w / 2, y - h / 2 - yOff, w, h, r, col);
}

void drawWaterDrop(Adafruit_GFX &g, int yOff, float x, float y, float r) {
  int ix = (int)x;
  int iy = (int)y - yOff;
  int ir = (int)r;
  g.fillCircle(ix, iy, ir, COL_DROP_MAIN);
  g.fillTriangle(ix - ir, iy - 1, ix + ir, iy - 1, ix, iy - (int)(r * 2.2f), COL_DROP_MAIN);
  g.fillCircle(ix - ir / 3, iy, max(1, ir / 3), COL_WHITE);
}

void drawSparkle(Adafruit_GFX &g, int yOff, int x, int y, int size, uint16_t color) {
  if (size <= 0) return;
  int sy = y - yOff;
  g.fillRect(x - size, sy - 1, size * 2 + 1, 3, color);
  g.fillRect(x - 1, sy - size, 3, size * 2 + 1, color);
}

const unsigned long BUG_DURATION_MS = 8500;

// Analytical flight path: swoops in, circles the plant sprout 2.5x, then zips off!
void evalBugPos(float p, int dir, float &outX, float &outY, int &outFacing, bool &outBehind) {
  const float rx = 56.0f;
  const float ry = 21.0f;
  const float entryX = 160.0f - dir * rx;
  const float exitX  = 160.0f + dir * rx;

  if (p < 0.20f) {
    float u = p / 0.20f;
    outX = (dir > 0) ? (-18.0f + u * (entryX + 18.0f)) : (338.0f - u * (338.0f - entryX));
    outY = 82.0f + (42.0f - 82.0f) * smoothStep(u) + sinf(u * 3.14159f) * 14.0f;
    outFacing = dir;
    outBehind = false;
  } else if (p <= 0.80f) {
    float u = (p - 0.20f) / 0.60f;
    float theta = u * 5.0f * 3.14159265f; // 2.5 full orbits around the sprout
    outX = 160.0f - dir * cosf(theta) * rx;
    outY = 42.0f + sinf(theta) * ry + sinf(theta * 2.0f) * 3.0f;
    float s = sinf(theta);
    outFacing = (s >= 0.0f) ? dir : -dir;
    outBehind = (s < 0.0f); // Top half of orbit passes behind the sprout!
  } else {
    float u = (p - 0.80f) / 0.20f;
    outX = (dir > 0) ? (exitX + u * (338.0f - exitX)) : (exitX - u * (exitX + 18.0f));
    outY = 42.0f + (76.0f - 42.0f) * smoothStep(u) - sinf(u * 3.14159f) * 14.0f;
    outFacing = dir;
    outBehind = false;
  }
}

// Draws the fluttering glowing yellow bug + tiny sparkle trail
void drawFlyingBug(Adafruit_GFX &g, int yOff, float p, int dir, float t) {
  // 3 tiny fading sparkle trail dots behind the bug
  for (int k = 1; k <= 3; k++) {
    float tp = p - k * 0.014f;
    if (tp <= 0.0f || tp >= 1.0f) continue;
    float tx, ty;
    int tf;
    bool tb;
    evalBugPos(tp, dir, tx, ty, tf, tb);
    if (ty >= yOff - 6 && ty <= yOff + STRIP_H + 6) {
      uint16_t trailCol = lerpColor565(COL_BLACK, COL_SPARKLE, 0.75f - k * 0.2f);
      g.fillCircle((int)tx, (int)ty - yOff, max(1, 3 - k), trailCol);
    }
  }

  float bx, by;
  int facing;
  bool behind;
  evalBugPos(p, dir, bx, by, facing, behind);

  if (by < yOff - 18 || by > yOff + STRIP_H + 18) return;

  int ix = (int)bx;
  int iy = (int)by - yOff;

  // Fast fluttering wings
  int wingLift = (int)(sinf(t * 52.0f) * 4.5f);
  g.fillCircle(ix - facing * 2, iy - 5 - wingLift, 4, COL_BUG_WING);
  g.fillCircle(ix + facing * 2, iy - 5 + wingLift / 2, 3, COL_WHITE);

  // Cute oval yellow body with dark bee stripe & tiny eye
  g.fillCircle(ix - facing * 4, iy, 4, COL_BUG_BODY);
  g.fillCircle(ix + facing * 2, iy, 5, COL_BUG_BODY);
  g.drawLine(ix - facing * 1, iy - 4, ix - facing * 1, iy + 4, COL_BLACK);
  g.drawLine(ix - facing * 2, iy - 4, ix - facing * 2, iy + 4, COL_BLACK);
  g.fillCircle(ix + facing * 4, iy - 1, 1, COL_BLACK);
}

// Draws the crawling red ladybug along the bottom (Strip 3: y = 180..239)
void drawLadybug(Adafruit_GFX &g, int yOff, float x, float y, int dir, bool paused, float t) {
  if (y < yOff - 18 || y > yOff + STRIP_H + 18) return;

  int ix = (int)x;
  int iy = (int)y - yOff;

  // Domed vivid red shell with flat bottom
  g.fillCircle(ix, iy + 2, 9, COL_LADYBUG_RED);
  g.fillRect(ix - 10, iy + 5, 20, 8, COL_BLACK);

  // Tiny scurrying legs underneath the flat shell bottom
  int step = paused ? 0 : (int)(sinf(t * 24.0f) * 2.0f);
  g.drawLine(ix - 5, iy + 5, ix - 7 + step, iy + 9, COL_LADYBUG_LEG);
  g.drawLine(ix,     iy + 5, ix - step,     iy + 9, COL_LADYBUG_LEG);
  g.drawLine(ix + 5, iy + 5, ix + 7 + step, iy + 9, COL_LADYBUG_LEG);

  // Cute dark-gray head + tiny white eye + wiggling antennae
  int hx = ix + dir * 8;
  g.fillCircle(hx, iy + 2, 4, COL_LADYBUG_LEG);
  g.fillCircle(hx + dir * 2, iy + 1, 1, COL_WHITE);

  int antWig = (int)(sinf(t * (paused ? 16.0f : 10.0f)) * 2.0f);
  g.drawLine(hx + dir * 2, iy - 1, hx + dir * 6, iy - 6 + antWig, COL_LADYBUG_LEG);
  g.drawLine(hx + dir * 3, iy,     hx + dir * 8, iy - 3 - antWig, COL_LADYBUG_LEG);

  // 3 cute black spots + subtle shell highlight
  g.fillCircle(ix - dir * 3, iy - 1, 2, COL_BLACK);
  g.fillCircle(ix + dir * 2, iy - 3, 2, COL_BLACK);
  g.fillCircle(ix + dir * 2, iy + 2, 2, COL_BLACK);
  g.fillCircle(ix - dir * 4, iy - 4, 1, COL_WHITE);
}

void startIdleEvent(IdleEvent ev, unsigned long now) {
  idleEvent = ev;
  idleEventStart = now;
  idleEventDir = (random(0, 2) == 0) ? 1 : -1;
  idleMood = MOOD_NORMAL;
  ladybugPaused = false;
  if (ev == EVENT_BUG) {
    int f;
    bool b;
    evalBugPos(0.0f, idleEventDir, bugX, bugY, f, b);
    Serial.println("Idle Event | Flying bug circling the plant!");
  } else if (ev == EVENT_LADYBUG) {
    ladybugX = (idleEventDir > 0) ? -18.0f : 338.0f;
    ladybugY = 224.0f;
    Serial.println("Idle Event | Ladybug crawling by!");
  }
}

void spawnSplash(float x, float y, int count) {
  int spawned = 0;
  for (int i = 0; i < NUM_SPLASHES && spawned < count; i++) {
    if (splashes[i].life <= 0.0f) {
      float ang = -0.35f - (random(0, 240) / 100.0f);
      float spd = 85.0f + random(0, 115); // px/sec (snappy splash!)
      splashes[i].x = x;
      splashes[i].y = y;
      splashes[i].vx = cosf(ang) * spd;
      splashes[i].vy = sinf(ang) * spd - 45.0f;
      splashes[i].life = 1.0f;
      splashes[i].color = (random(0, 2) == 0) ? COL_DROP_LIGHT : COL_DROP_MAIN;
      spawned++;
    }
  }
}

void respawnDrop(WaterDrop &d, int maxDelayY) {
  d.x = random(18, SCREEN_W - 18);
  d.y = -random(12, maxDelayY);
  d.speed = 310.0f + random(0, 180); // Fast, lively raindrop speed (px/sec)
  d.radius = 4.0f + (random(0, 30) / 10.0f);
  d.active = true;
}

void initWaterParticles(bool startActive) {
  for (int i = 0; i < NUM_DROPS; i++) {
    respawnDrop(drops[i], 240);
    drops[i].active = startActive;
  }
  for (int i = 0; i < NUM_SPLASHES; i++) {
    splashes[i].life = 0.0f;
  }
}

void updateWaterParticles(float dt) {
  for (int i = 0; i < NUM_DROPS; i++) {
    if (!drops[i].active) {
      if (faceState == FACE_WATERED) {
        respawnDrop(drops[i], 140);
      }
      continue;
    }

    // Time-based fall with gravity acceleration
    drops[i].speed = min(640.0f, drops[i].speed + 460.0f * dt);
    drops[i].y += drops[i].speed * dt;

    bool hitSprout = (drops[i].y > 32 && drops[i].y < 54 && fabsf(drops[i].x - 160) < 30);
    bool hitBottom = (drops[i].y > SCREEN_H - 10);

    if (hitSprout || hitBottom) {
      spawnSplash(drops[i].x, min(drops[i].y, (float)(SCREEN_H - 10)), hitSprout ? 3 : 4);
      if (faceState == FACE_WATERED) {
        respawnDrop(drops[i], 110);
      } else {
        // Let remaining raindrops drain cleanly offscreen when returning to Idle
        drops[i].active = false;
      }
    }
  }

  for (int i = 0; i < NUM_SPLASHES; i++) {
    if (splashes[i].life > 0.0f) {
      splashes[i].x += splashes[i].vx * dt;
      splashes[i].y += splashes[i].vy * dt;
      splashes[i].vy += 450.0f * dt;
      splashes[i].life -= 2.8f * dt;
    }
  }
}

void triggerWateredAnimation(bool autoReturn) {
  faceState = FACE_WATERED;
  wateredAutoReturn = autoReturn;
  wateredStartTime = millis();
  lastActivityTime = millis();
  // Activate droplets above screen so they rain in smoothly (don't teleport existing drops)
  for (int i = 0; i < NUM_DROPS; i++) {
    if (!drops[i].active) respawnDrop(drops[i], 220);
  }
  Serial.println("Face       | -> GETTING WATERED animation!");
}

void updateFaceAnimations(unsigned long now) {
  if (lastAnimFrameTime == 0) lastAnimFrameTime = now;
  float dt = constrain((now - lastAnimFrameTime) / 1000.0f, 0.001f, 0.1f);
  lastAnimFrameTime = now;

  // Smoothly blend between Idle (0.0) and Getting Watered (1.0) over ~0.45 seconds
  float waterTarget = (faceState == FACE_WATERED) ? 1.0f : 0.0f;
  float waterStep = dt / 0.45f;
  if (waterBlendLinear < waterTarget) waterBlendLinear = min(waterTarget, waterBlendLinear + waterStep);
  else if (waterBlendLinear > waterTarget) waterBlendLinear = max(waterTarget, waterBlendLinear - waterStep);

  // Smoothly blend into Almost Dead / Thirsty (1.0) over ~0.55 seconds
  float thirstyTarget = (faceState == FACE_THIRSTY) ? 1.0f : 0.0f;
  float thirstyStep = dt / 0.55f;
  if (thirstyBlendLinear < thirstyTarget) thirstyBlendLinear = min(thirstyTarget, thirstyBlendLinear + thirstyStep);
  else if (thirstyBlendLinear > thirstyTarget) thirstyBlendLinear = max(thirstyTarget, thirstyBlendLinear - thirstyStep);

  // Smoothly blend idle content squint micro-mood over ~0.30 seconds
  float contentTarget = (faceState == FACE_IDLE && idleEvent == EVENT_NONE && idleMood == MOOD_CONTENT) ? 1.0f : 0.0f;
  float contentStep = dt / 0.30f;
  if (contentBlendLinear < contentTarget) contentBlendLinear = min(contentTarget, contentBlendLinear + contentStep);
  else if (contentBlendLinear > contentTarget) contentBlendLinear = max(contentTarget, contentBlendLinear - contentStep);

  // Time-based gaze smoothing (snappier when tracking a flying bug!)
  float gazeSpeed = (idleEvent == EVENT_BUG) ? 9.0f : 5.5f;
  float gazeLerp = 1.0f - expf(-dt * gazeSpeed);
  gazeX += (targetGazeX - gazeX) * gazeLerp;
  gazeY += (targetGazeY - gazeY) * gazeLerp;

  if (faceState == FACE_IDLE) {
    // --- Occasional Idle Visitor Events (Flying Bug / Crawling Ladybug) ---
    if (idleEvent == EVENT_NONE && now >= nextIdleEvent && waterBlendLinear < 0.05f && thirstyBlendLinear < 0.05f) {
      startIdleEvent((random(0, 2) == 0) ? EVENT_BUG : EVENT_LADYBUG, now);
    }

    if (idleEvent == EVENT_BUG) {
      float p = (float)(now - idleEventStart) / (float)BUG_DURATION_MS;
      if (p >= 1.0f) {
        idleEvent = EVENT_NONE;
        nextIdleEvent = now + random(11000, 20000);
        targetGazeX = 0; targetGazeY = 0;
        nextGazeChange = now + 1500;
      } else {
        int f;
        bool b;
        evalBugPos(p, idleEventDir, bugX, bugY, f, b);
        targetGazeX = constrain((bugX - 160.0f) * 0.22f, -24.0f, 24.0f);
        targetGazeY = constrain((bugY - 140.0f) * 0.19f, -18.0f, 14.0f);
      }
    } else if (idleEvent == EVENT_LADYBUG) {
      float p = (float)(now - idleEventStart) / 7200.0f;
      if (p >= 1.0f) {
        idleEvent = EVENT_NONE;
        ladybugPaused = false;
        nextIdleEvent = now + random(11000, 20000);
        targetGazeX = 0; targetGazeY = 0;
        nextGazeChange = now + 1500;
      } else {
        float moveP;
        if (p < 0.42f) {
          ladybugPaused = false;
          moveP = (p / 0.42f) * 0.5f;
        } else if (p <= 0.58f) {
          ladybugPaused = true;
          moveP = 0.5f;
        } else {
          ladybugPaused = false;
          moveP = 0.5f + ((p - 0.58f) / 0.42f) * 0.5f;
        }
        ladybugX = (idleEventDir > 0) ? (-18.0f + moveP * 356.0f) : (338.0f - moveP * 356.0f);
        ladybugY = 224.0f + (ladybugPaused ? 0.0f : sinf((now / 1000.0f) * 22.0f) * 1.2f);
        targetGazeX = constrain((ladybugX - 160.0f) * 0.16f, -24.0f, 24.0f);
        targetGazeY = 18.0f; // Look down toward the crawling ladybug
      }
    } else if (now >= nextGazeChange) {
      int choice = random(0, 6);
      if (choice <= 1)      { targetGazeX = 0;   targetGazeY = 0; }
      else if (choice == 2) { targetGazeX = -16; targetGazeY = -3; }
      else if (choice == 3) { targetGazeX = 16;  targetGazeY = -3; }
      else if (choice == 4) { targetGazeX = -10; targetGazeY = -10; }
      else                  { targetGazeX = 10;  targetGazeY = 6; }
      nextGazeChange = now + random(1800, 4200);
    }

    if (!isBlinking && now >= nextBlinkTime) {
      isBlinking = true;
      blinkStartTime = now;
      if (blinksRemaining == 0 && random(0, 4) == 0) {
        blinksRemaining = 1;
      }
    }

    if (isBlinking) {
      float p = (float)(now - blinkStartTime) / 170.0f;
      if (p >= 1.0f) {
        blinkAmount = 0.0f;
        isBlinking = false;
        if (blinksRemaining > 0) {
          blinksRemaining--;
          nextBlinkTime = now + 110;
        } else {
          nextBlinkTime = now + random(2400, 5200);
        }
      } else {
        blinkAmount = sinf(p * 3.14159f);
      }
    }

    if (idleEvent == EVENT_NONE) {
      if (idleMood != MOOD_NORMAL && now >= idleMoodEnd) {
        idleMood = MOOD_NORMAL;
      } else if (idleMood == MOOD_NORMAL && now >= nextIdleMood) {
        idleMood = (random(0, 2) == 0) ? MOOD_CONTENT : MOOD_CURIOUS;
        idleMoodEnd = now + random(1400, 2200);
        nextIdleMood = now + random(7000, 12000);
      }
    } else {
      idleMood = MOOD_NORMAL;
    }
  } else {
    blinkAmount = 0.0f;
    isBlinking = false;
    idleMood = MOOD_NORMAL;
    idleEvent = EVENT_NONE;
  }

  // Always step active droplets & splashes so they smoothly drain out on exit
  updateWaterParticles(dt);
}

void drawFaceScene(Adafruit_GFX &g, int yOff, unsigned long now) {
  float t = now / 1000.0f;
  float wb = smoothStep(waterBlendLinear);
  float tb = smoothStep(thirstyBlendLinear);
  float cb = smoothStep(contentBlendLinear);
  float happyBlend = max(wb, cb);
  float idleWeight = max(0.0f, 1.0f - max(wb, tb));

  // Smoothly blend breathing bob <-> joyful watering bounce <-> weak exhausted slump
  float idleBob    = sinf(t * 1.9f) * 3.0f;
  float bounce     = fabsf(sinf(t * 7.5f));
  float waterBob   = -bounce * 7.0f;
  float thirstyBob = sinf(t * 1.1f) * 2.5f + 4.0f; // Slumped slightly above cracked earth
  float faceBob    = idleBob * idleWeight + waterBob * wb + thirstyBob * tb;

  // Smoothly blend leaf sway, perkiness & wilt
  float idleSway    = sinf(t * 1.5f);
  float waterSway   = sinf(t * 9.0f) * 1.4f;
  float thirstySway = sinf(t * 0.9f) * 0.35f; // Weak sluggish sway
  float sway        = idleSway * idleWeight + waterSway * wb + thirstySway * tb;
  float perkiness   = (0.7f + bounce * 0.3f) * wb;

  // Smoothly center gaze when watered or exhausted
  float effGazeX = gazeX * idleWeight;
  float effGazeY = gazeY * idleWeight;
  float dizzySwayX = sinf(t * 1.4f) * 4.0f * tb;

  // Check if flying bug is currently passing BEHIND the plant sprout for true 3D orbit depth!
  float bugP = 0.0f;
  bool bugBehindSprout = false;
  if (idleEvent == EVENT_BUG && wb < 0.2f && tb < 0.2f) {
    bugP = constrain((float)(now - idleEventStart) / (float)BUG_DURATION_MS, 0.0f, 1.0f);
    float tmpX, tmpY;
    int tmpF;
    evalBugPos(bugP, idleEventDir, tmpX, tmpY, tmpF, bugBehindSprout);
    if (bugP > 0.20f && bugP < 0.80f) {
      // Gentle flutter on the sprout leaves as the bug buzzes right around them
      sway += sinf(t * 14.0f) * 0.35f;
    }
  }

  // 1. Potted-plant sprout at top center (strip 0: y = 0..59)
  if (yOff < STRIP_H) {
    if (idleEvent == EVENT_BUG && bugBehindSprout && wb < 0.2f && tb < 0.2f) {
      drawFlyingBug(g, yOff, bugP, idleEventDir, t);
    }
    drawSprout(g, yOff, 160.0f + effGazeX * 0.12f, 50.0f + faceBob * 0.45f, sway, perkiness, tb);
  }

  // 2. Dark dried-dirt bottom gradient + drought cracks (Strips 2..3: y = 120..239)
  if (tb > 0.05f && yOff >= 120) {
    drawDryGround(g, yOff, tb);
  }

  // 3. Eyes & Blush (strips 1..3: y = 60..239)
  if (yOff >= STRIP_H) {
    uint16_t eyeColor = lerpColor565(COL_EYE_MAIN, COL_EYE_WATER, wb);
    if (tb > 0.01f) {
      // Weak "low-battery" breathing glow in warm parched amber-orange
      float weakPulse = 0.65f + 0.35f * (0.5f + 0.5f * sinf(t * 2.4f));
      uint16_t dimThirsty = lerpColor565(COL_BLACK, COL_EYE_THIRSTY, weakPulse);
      eyeColor = lerpColor565(eyeColor, dimThirsty, tb);
    }

    int leftEyeX  = (int)(98.0f  - 2.0f * wb + effGazeX + dizzySwayX);
    int rightEyeX = (int)(222.0f + 2.0f * wb + effGazeX + dizzySwayX);
    int eyeY      = (int)(140.0f + 8.0f * happyBlend + 4.0f * tb + effGazeY + faceBob);

    if (tb >= 0.45f && wb < 0.45f) {
      // Exhausted almost-dead rounded X  X eyes
      float p = (tb - 0.45f) / 0.55f;
      int halfSz = 12 + (int)(15.0f * p);
      int rad    = 4  + (int)(3.0f * p);
      drawDeadXEye(g, yOff, leftEyeX,  eyeY, halfSz, rad, eyeColor);
      drawDeadXEye(g, yOff, rightEyeX, eyeY, halfSz, rad, eyeColor);
    } else if (happyBlend >= 0.45f) {
      // Joyful happy ^  ^ arc eyes
      float p = (happyBlend - 0.45f) / 0.55f;
      int arcR  = 28 + (int)(10.0f * p);
      int arcTh = 9  + (int)(4.0f * p);
      drawHappyArcEye(g, yOff, leftEyeX,  eyeY, arcR, arcTh, eyeColor);
      drawHappyArcEye(g, yOff, rightEyeX, eyeY, arcR, arcTh, eyeColor);
    } else {
      // Standard glowing robot-pet eyes (squishing down smoothly during transitions)
      float transP = max(happyBlend, tb) / 0.45f;
      float morphBlink = max(blinkAmount, transP * 0.82f);

      int leftW  = 72 - (int)(effGazeX * 0.25f);
      int rightW = 72 + (int)(effGazeX * 0.25f);
      int leftH  = 86;
      int rightH = 86;
      if (idleEvent == EVENT_BUG && wb < 0.1f && tb < 0.1f) {
        // Wide fascinated eyes while tracking the flying bug!
        leftH  += 6;
        rightH += 6;
      } else if ((idleMood == MOOD_CURIOUS || (idleEvent == EVENT_LADYBUG && ladybugPaused)) && wb < 0.1f && tb < 0.1f) {
        // Curious tilt when inspecting the paused ladybug or feeling curious
        leftH -= 10;
        rightH += 6;
      }
      drawRobotEye(g, yOff, leftEyeX,  eyeY, leftW,  leftH,  morphBlink, effGazeX, effGazeY, eyeColor);
      drawRobotEye(g, yOff, rightEyeX, eyeY, rightW, rightH, morphBlink, effGazeX, effGazeY, eyeColor);
    }

    // Rosy cheeks (only when happy/watered, fade out when thirsty)
    float blushAlpha = happyBlend * (1.0f - tb);
    if (blushAlpha > 0.05f) {
      int blushLX = (int)(leftEyeX  - 34.0f - 8.0f * wb);
      int blushRX = (int)(rightEyeX + 34.0f + 8.0f * wb);
      drawBlush(g, yOff, blushLX, blushRX, eyeY + 28, blushAlpha);
    }
  }

  // 3b. Occasional Idle Visitors (Flying Bug in front / Crawling Ladybug)
  if (idleEvent == EVENT_BUG && wb < 0.2f && tb < 0.2f) {
    if (!bugBehindSprout || yOff >= STRIP_H) {
      drawFlyingBug(g, yOff, bugP, idleEventDir, t);
    }
  } else if (idleEvent == EVENT_LADYBUG && yOff >= 180 && wb < 0.2f && tb < 0.2f) {
    drawLadybug(g, yOff, ladybugX, ladybugY, idleEventDir, ladybugPaused, t);
  }

  // 4. Twinkling sparkles smoothly scale in/out with wb
  if (wb > 0.05f) {
    int sp1 = (int)(fabsf(sinf(t * 6.0f)) * 7.0f * wb);
    int sp2 = (int)(fabsf(cosf(t * 5.2f + 1.1f)) * 6.0f * wb);
    if (76  >= yOff - 10 && 76  <= yOff + STRIP_H + 10) drawSparkle(g, yOff, 42,  76,  sp1, COL_SPARKLE);
    if (84  >= yOff - 10 && 84  <= yOff + STRIP_H + 10) drawSparkle(g, yOff, 278, 84,  sp2, COL_SPARKLE);
    if (206 >= yOff - 10 && 206 <= yOff + STRIP_H + 10) drawSparkle(g, yOff, 268, 206, max(0, sp1 - 1), COL_SPARKLE);
  }

  // 5. Foreground falling water droplets & splashes (culled per strip)
  for (int i = 0; i < NUM_DROPS; i++) {
    if (drops[i].active &&
        drops[i].y >= yOff - 22 && drops[i].y <= yOff + STRIP_H + 22) {
      drawWaterDrop(g, yOff, drops[i].x, drops[i].y, drops[i].radius);
    }
  }
  for (int i = 0; i < NUM_SPLASHES; i++) {
    if (splashes[i].life > 0.0f &&
        splashes[i].y >= yOff - 8 && splashes[i].y <= yOff + STRIP_H + 8) {
      int r = max(1, (int)(splashes[i].life * 3.5f));
      g.fillCircle((int)splashes[i].x, (int)splashes[i].y - yOff, r, splashes[i].color);
    }
  }
}

void renderFaceFrame(unsigned long now) {
  // Fast hardware bulk SPI transfer (~8-10x faster than drawRGBBitmap!)
  uint16_t *buf = canvas.getBuffer();
  const uint32_t stripPixels = (uint32_t)SCREEN_W * STRIP_H;

  tft.startWrite();
  for (int strip = 0; strip < SCREEN_H / STRIP_H; strip++) {
    int yOff = strip * STRIP_H;
    memset(buf, 0, stripPixels * sizeof(uint16_t)); // Instant pure-black clear in RAM
    drawFaceScene(canvas, yOff, now);
    tft.setAddrWindow(0, yOff, SCREEN_W, STRIP_H);
    tft.writePixels(buf, stripPixels);
  }
  tft.endWrite();
}

// ============================================================================
// Landscape 320x240 Info Panel Drawing Functions
// ============================================================================
void drawInfoCardFrame(int x, int y, int w, int h, const char *title) {
  tft.fillRoundRect(x, y, w, h, 6, COL_CARD_BG);
  tft.drawRoundRect(x, y, w, h, 6, COL_CARD_BORDER);
  tft.setTextColor(COL_LABEL);
  tft.setTextSize(1);
  tft.setCursor(x + 8, y + 6);
  tft.print(title);
}

void drawInfoStaticLayout() {
  tft.fillScreen(COL_INFO_BG);

  // Header bar (320 x 32)
  tft.fillRect(0, 0, SCREEN_W, 32, COL_HEADER);
  tft.setTextColor(COL_WHITE);
  tft.setTextSize(2);
  tft.setCursor(10, 8);
  tft.print("PLANTPOT INFO");

  tft.setTextColor(COL_LABEL);
  tft.setTextSize(1);
  tft.setCursor(246, 12);
  tft.print("Tap: Face");

  // 2x2 Sensor Cards + Bottom Status Bar
  drawInfoCardFrame(8,   40,  148, 72, "AIR (DHT22)");
  drawInfoCardFrame(164, 40,  148, 72, "SOIL MOISTURE");
  drawInfoCardFrame(8,   120, 148, 66, "LIGHT (VEML7700)");
  drawInfoCardFrame(164, 120, 148, 66, "WEIGHT (HX711)");

  tft.fillRoundRect(8, 194, 304, 38, 6, COL_CARD_BG);
  tft.drawRoundRect(8, 194, 304, 38, 6, COL_CARD_BORDER);
}

void updateInfoPanel() {
  // --- Header Wi-Fi status badge ---
  tft.fillRect(174, 6, 68, 20, COL_HEADER);
  tft.setTextSize(1);
  tft.setCursor(178, 12);
#if ENABLE_FIREBASE_SYNC
  if (wifiConnected) {
    tft.setTextColor(COL_EYE_MAIN);
    tft.print("WiFi: ON");
  } else if (wifiSsid.length() == 0) {
    tft.setTextColor(COL_LABEL);
    tft.print("No WiFi");
  } else {
    tft.setTextColor(COL_ORANGE);
    tft.print("WiFi:...");
  }
#else
  tft.setTextColor(COL_LABEL);
  tft.print("Offline");
#endif

  // --- Top-Left: DHT22 Temp & Humidity ---
  tft.fillRect(14, 56, 136, 50, COL_CARD_BG);
  if (data.dhtOk) {
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_CYAN);
    tft.setCursor(16, 58);
    tft.print(data.tempC, 1);
    tft.print(" C");

    tft.setTextColor(COL_WHITE);
    tft.setCursor(16, 84);
    tft.print(data.humidity, 0);
    tft.print(" % RH");
  } else {
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_RED);
    tft.setCursor(16, 70);
    tft.print("Error");
  }

  // --- Top-Right: Soil Moisture + Progress Bar ---
  tft.fillRect(170, 56, 136, 50, COL_CARD_BG);
  uint16_t moistColor = ST77XX_GREEN;
  if (data.moisturePercent < 25)      moistColor = ST77XX_RED;
  else if (data.moisturePercent < 50) moistColor = COL_ORANGE;

  tft.setTextSize(2);
  tft.setTextColor(moistColor);
  tft.setCursor(172, 58);
  tft.print(data.moisturePercent);
  tft.print("%");

  tft.setTextSize(1);
  tft.setTextColor(COL_LABEL);
  tft.setCursor(236, 64);
  tft.print("Raw:");
  tft.print(data.moistureRaw);

  tft.drawRect(172, 86, 132, 12, COL_CARD_BORDER);
  int fillW = map(data.moisturePercent, 0, 100, 0, 130);
  if (fillW > 0) {
    tft.fillRect(173, 87, fillW, 10, moistColor);
  }

  // --- Bottom-Left: VEML7700 Light ---
  tft.fillRect(14, 136, 136, 44, COL_CARD_BG);
  if (data.luxOk) {
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_YELLOW);
    tft.setCursor(16, 140);
    tft.print(data.lux, 1);
    tft.setTextSize(1);
    tft.setTextColor(COL_LABEL);
    tft.setCursor(16, 164);
    tft.print("lux");
  } else {
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_RED);
    tft.setCursor(16, 148);
    tft.print("Error");
  }

  // --- Bottom-Right: HX711 Weight ---
  tft.fillRect(170, 136, 136, 44, COL_CARD_BG);
  if (data.weightOk) {
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_GREEN);
    tft.setCursor(172, 140);
    tft.print(data.weightGrams, 1);
    tft.print("g");

    tft.setTextSize(1);
    tft.setTextColor(COL_LABEL);
    tft.setCursor(172, 164);
    tft.print(data.weightGrams / 1000.0f, 3);
    tft.print(" kg");
  } else {
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_RED);
    tft.setCursor(172, 148);
    tft.print("Error");
  }

  // --- Bottom Status / Pot ID & Pairing PIN Bar ---
  tft.fillRect(14, 198, 292, 30, COL_CARD_BG);
  tft.setTextSize(2);
  tft.setCursor(18, 205);
  if (data.moisturePercent < 25) {
    tft.setTextColor(ST77XX_RED);
    tft.print("WATER PLANT!");
  } else if (data.moisturePercent < 50) {
    tft.setTextColor(COL_ORANGE);
    tft.print("SOIL DRYING");
  } else {
    tft.setTextColor(ST77XX_GREEN);
    tft.print("MOISTURE OK");
  }

  tft.setTextSize(1);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(174, 201);
  tft.print("ID: ");
  tft.print(potId);

  tft.setTextColor(ST77XX_YELLOW);
  tft.setCursor(174, 215);
  tft.print("PIN: ");
  tft.print(pairPin);

#if ENABLE_BATTERY_MONITOR
  if (data.batteryOk) {
    tft.setTextColor(data.batteryPercent < 20 ? ST77XX_RED : COL_LABEL);
    tft.setCursor(256, 215);
    tft.print("BAT ");
    tft.print(data.batteryPercent);
    tft.print("%");
  }
#endif
}

void switchView(ScreenView newView) {
  currentView = newView;
  if (currentView == VIEW_INFO) {
    Serial.println("View       | -> INFO PANEL (returns to Face in 30s)");
    drawInfoStaticLayout();
    updateInfoPanel();
    infoViewStartTime = millis();
    lastInfoRedraw = millis();
  } else {
    Serial.println("View       | -> ROBOT-PET FACE");
    tft.fillScreen(COL_BLACK);
  }
}

// ============================================================================
// Device Identity, NVS Storage & Non-Blocking Wi-Fi / Firebase Sync (Core 0)
// ============================================================================
void initDeviceIdentity() {
  // Derive permanent, unique Pot ID from ESP32 factory eFuse MAC (last 3 NIC bytes)
  uint64_t mac = ESP.getEfuseMac();
  uint8_t b3 = (mac >> 24) & 0xFF;
  uint8_t b4 = (mac >> 32) & 0xFF;
  uint8_t b5 = (mac >> 40) & 0xFF;
  char suffix[8];
  snprintf(suffix, sizeof(suffix), "%02X%02X%02X", b3, b4, b5);
  potId  = String("SM-") + suffix;
  apSsid = String("Soilmate-") + suffix;

  Preferences prefs;
  prefs.begin("soilmate", false);
  wifiSsid = prefs.getString("ssid", "");
  wifiPass = prefs.getString("pass", "");
  pairPin  = prefs.getString("pin", "");

  if (pairPin.length() != 6) {
    char pinBuf[8];
    snprintf(pinBuf, sizeof(pinBuf), "%06lu", (unsigned long)(esp_random() % 1000000UL));
    pairPin = String(pinBuf);
    prefs.putString("pin", pairPin);
  }
  prefs.end();

  Serial.printf("Identity   | Pot ID: %s | Pairing PIN: %s | Saved Wi-Fi: %s\n",
                potId.c_str(), pairPin.c_str(),
                wifiSsid.length() > 0 ? wifiSsid.c_str() : "(none)");
}

void saveWifiCredentials(const String &ssid, const String &pass) {
  Preferences prefs;
  prefs.begin("soilmate", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
  wifiSsid = ssid;
  wifiPass = pass;
}

void clearWifiCredentials() {
  Preferences prefs;
  prefs.begin("soilmate", false);
  prefs.remove("ssid");
  prefs.remove("pass");
  prefs.end();
  wifiSsid = "";
  wifiPass = "";
}

void regeneratePairPin() {
  char pinBuf[8];
  snprintf(pinBuf, sizeof(pinBuf), "%06lu", (unsigned long)(esp_random() % 1000000UL));
  pairPin = String(pinBuf);
  Preferences prefs;
  prefs.begin("soilmate", false);
  prefs.putString("pin", pairPin);
  prefs.end();
  Serial.printf("Identity   | New Pairing PIN: %s (remember to unclaim in app first if already paired)\n",
                pairPin.c_str());
  forceImmediateUpload = true;
}

bool wifiCredentialsConfigured() {
  return wifiSsid.length() > 0;
}

void publishSensorSnapshot() {
  portENTER_CRITICAL(&syncMux);
  sharedSnapshot.moisturePercent = data.moisturePercent;
  sharedSnapshot.dhtOk           = data.dhtOk;
  sharedSnapshot.tempC           = data.tempC;
  sharedSnapshot.humidity        = data.humidity;
  sharedSnapshot.luxOk           = data.luxOk;
  sharedSnapshot.lux             = data.lux;
  sharedSnapshot.weightOk        = data.weightOk;
  sharedSnapshot.weightGrams     = data.weightGrams;
  sharedSnapshot.batteryOk       = data.batteryOk;
  sharedSnapshot.batteryPercent  = data.batteryPercent;
  sharedSnapshot.valid           = true;
  portEXIT_CRITICAL(&syncMux);
}

bool copySensorSnapshot(UploadSnapshot &out) {
  portENTER_CRITICAL(&syncMux);
  out = sharedSnapshot;
  portEXIT_CRITICAL(&syncMux);
  return out.valid;
}

float cleanJsonFloat(float v) {
  if (isnan(v) || isinf(v)) return 0.0f;
  return (fabsf(v) < 0.05f) ? 0.0f : v;
}

void disconnectWiFiOff() {
  if (WiFi.getMode() != WIFI_OFF) {
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
  }
  wifiConnected = false;
}

bool connectWiFiBlocking(unsigned long timeoutMs, bool abortOnPause) {
  if (!wifiCredentialsConfigured()) return false;
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    return true;
  }

  Serial.print("WiFi       | Connecting to ");
  Serial.print(wifiSsid);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true); // Modem sleep saves battery while keeping Wi-Fi connected
  WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start < timeoutMs)) {
    if (abortOnPause && syncRequestPause) {
      Serial.println(" aborted (sleep)");
      disconnectWiFiOff();
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(250));
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    Serial.print(" connected, IP ");
    Serial.println(WiFi.localIP());
    return true;
  }

  Serial.println(" FAILED (check SSID/password, 2.4 GHz only)");
  wifiConnected = false;
  return false;
}

bool syncNtpTime(bool abortOnPause) {
  if (time(nullptr) >= MIN_VALID_TIME) return true;
  configTime(GMT_OFFSET_SEC, 0, "pool.ntp.org", "time.google.com");
  for (int i = 0; i < 24; i++) {
    if (time(nullptr) >= MIN_VALID_TIME) return true;
    if (abortOnPause && syncRequestPause) return false;
    vTaskDelay(pdMS_TO_TICKS(500));
  }
  Serial.println("WiFi       | ERROR: NTP time sync failed");
  return false;
}

bool sendToFirebase(const String &path, const String &json, bool usePut) {
  WiFiClientSecure client;
  client.setInsecure(); // Skips root CA bundle for simplicity on ESP32

  HTTPClient http;
  String url = String(DATABASE_URL) + path;
  if (!http.begin(client, url)) {
    Serial.println("Firebase   | ERROR: http.begin failed (check DATABASE_URL)");
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);

  int code = usePut ? http.PUT(json) : http.PATCH(json);
  if (code == 200) {
    http.end();
    return true;
  }

  Serial.printf("Firebase   | ERROR: HTTP %d", code);
  if (code > 0) {
    Serial.print(" - ");
    Serial.print(http.getString());
  }
  Serial.println();
  http.end();
  return false;
}

void buildLatestJson(const UploadSnapshot &snap, time_t nowSec, char *out, size_t outSize) {
  struct tm timeInfo;
  localtime_r(&nowSec, &timeInfo);
  char dateText[24];
  strftime(dateText, sizeof(dateText), "%Y-%m-%d %H:%M:%S", &timeInfo);

  int pos = snprintf(out, outSize, "{\"moisture\":%d", snap.moisturePercent);
  if (snap.dhtOk && !isnan(snap.tempC) && !isnan(snap.humidity)) {
    pos += snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0,
                    ",\"temperature\":%.1f,\"humidity\":%.1f",
                    cleanJsonFloat(snap.tempC), cleanJsonFloat(snap.humidity));
  }
  if (snap.luxOk && !isnan(snap.lux)) {
    int luxInt = max(0, (int)(snap.lux + 0.5f));
    pos += snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0,
                    ",\"light\":%d", luxInt);
  }
  if (snap.weightOk && !isnan(snap.weightGrams)) {
    pos += snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0,
                    ",\"weight\":%.1f", cleanJsonFloat(snap.weightGrams));
  }
#if ENABLE_BATTERY_MONITOR
  if (snap.batteryOk) {
    pos += snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0,
                    ",\"battery\":%d", snap.batteryPercent);
  }
#endif
  snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0,
           ",\"pairPin\":\"%s\",\"lastUpdated\":%lu,\"dateTime\":\"%s\"}",
           pairPin.c_str(), (unsigned long)nowSec, dateText);
}

void buildHistoryJson(const UploadSnapshot &snap, char *out, size_t outSize) {
  int pos = snprintf(out, outSize, "{\"moisture\":%d", snap.moisturePercent);
  if (snap.dhtOk && !isnan(snap.tempC) && !isnan(snap.humidity)) {
    pos += snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0,
                    ",\"temperature\":%.1f,\"humidity\":%.1f",
                    cleanJsonFloat(snap.tempC), cleanJsonFloat(snap.humidity));
  }
  if (snap.luxOk && !isnan(snap.lux)) {
    int luxInt = max(0, (int)(snap.lux + 0.5f));
    pos += snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0,
                    ",\"light\":%d", luxInt);
  }
  if (snap.weightOk && !isnan(snap.weightGrams)) {
    pos += snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0,
                    ",\"weight\":%.1f", cleanJsonFloat(snap.weightGrams));
  }
  snprintf(out + pos, (pos < (int)outSize) ? outSize - pos : 0, "}");
}

bool uploadReadingToFirebase(const UploadSnapshot &snap, bool saveHistory) {
  time_t nowSec = time(nullptr);
  if (nowSec < MIN_VALID_TIME) return false;

  char latestJson[288];
  buildLatestJson(snap, nowSec, latestJson, sizeof(latestJson));

  String latestPath = String("/pots/") + potId + ".json";
  bool ok = sendToFirebase(latestPath, String(latestJson), false);
  lastUploadUs = esp_timer_get_time(); // Advance timer either way to avoid tight retry loops
  if (ok) {
    Serial.print("Firebase   | Uploaded to ");
    Serial.print(potId);
    Serial.print(": ");
    Serial.println(latestJson);
  }

  if (saveHistory && ok) {
    char histJson[180];
    buildHistoryJson(snap, histJson, sizeof(histJson));
    String histPath = String("/history/") + potId + "/" + String((unsigned long)nowSec) + ".json";
    if (sendToFirebase(histPath, String(histJson), true)) {
      lastHistoryUs = esp_timer_get_time();
      Serial.println("Firebase   | History point saved");
    }
  }
  return ok;
}

void firebaseSyncTask(void *param) {
  (void)param;
  unsigned long lastRetryAttemptMs = 0;

  while (true) {
    if (syncRequestPause) {
      if (!syncPaused) {
        disconnectWiFiOff();
        syncPaused = true;
      }
      lastRetryAttemptMs = 0; // Reconnect immediately once woken from sleep
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    syncPaused = false;

    if (!wifiCredentialsConfigured()) {
      vTaskDelay(pdMS_TO_TICKS(2000));
      continue;
    }

    if (WiFi.status() != WL_CONNECTED) {
      wifiConnected = false;
      unsigned long nowMs = millis();
      if (lastRetryAttemptMs == 0 || (nowMs - lastRetryAttemptMs >= WIFI_RETRY_BACKOFF_MS)) {
        lastRetryAttemptMs = nowMs;
        if (connectWiFiBlocking(WIFI_CONNECT_TIMEOUT_MS, true)) {
          syncNtpTime(true);
        }
      }
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    wifiConnected = true;
    int64_t nowUs = esp_timer_get_time();
    bool uploadDue = forceImmediateUpload ||
                     (lastUploadUs == 0) ||
                     (nowUs - lastUploadUs >= (int64_t)WIFI_UPLOAD_INTERVAL_MS * 1000LL);
    bool historyDue = (lastHistoryUs == 0) ||
                      (nowUs - lastHistoryUs >= (int64_t)WIFI_HISTORY_INTERVAL_MS * 1000LL);

    if (uploadDue && !syncRequestPause) {
      UploadSnapshot snap;
      if (copySensorSnapshot(snap)) {
        if (syncNtpTime(true) && !syncRequestPause) {
          forceImmediateUpload = false;
          uploadReadingToFirebase(snap, historyDue);
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

void startFirebaseSyncTask() {
#if ENABLE_FIREBASE_SYNC
  if (firebaseTaskHandle != nullptr) return;
  syncRequestPause = false;
  syncPaused = false;
  xTaskCreatePinnedToCore(firebaseSyncTask, "firebaseSync", 10240, nullptr, 1, &firebaseTaskHandle, 0);
#else
  syncPaused = true;
#endif
}

void pauseFirebaseSyncForSleep() {
#if ENABLE_FIREBASE_SYNC
  if (firebaseTaskHandle == nullptr) return;
  syncRequestPause = true;
  unsigned long waitStart = millis();
  while (!syncPaused && (millis() - waitStart < 12000)) {
    delay(20);
  }
  // Ensure Wi-Fi radio is fully off before entering light sleep
  disconnectWiFiOff();
#endif
}

void resumeFirebaseSyncAfterSleep(bool immediateUpload) {
#if ENABLE_FIREBASE_SYNC
  if (firebaseTaskHandle == nullptr) return;
  if (immediateUpload) forceImmediateUpload = true;
  syncRequestPause = false;
#else
  (void)immediateUpload;
#endif
}

// ============================================================================
// Built-in Captive Portal Wi-Fi Setup (No Reflashing Needed!)
// Triggered automatically on first boot (no saved Wi-Fi), by holding the
// touch button >= 5 seconds, or via Serial command "wifi" / "resetwifi".
// ============================================================================
String escapeHtml(const String &in) {
  String out;
  out.reserve(in.length() + 16);
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '&')      out += F("&amp;");
    else if (c == '<') out += F("&lt;");
    else if (c == '>') out += F("&gt;");
    else if (c == '"') out += F("&quot;");
    else if (c == '\'') out += F("&#39;");
    else               out += c;
  }
  return out;
}

String scanWifiOptionsHtml(bool keepSoftAp) {
  if (keepSoftAp) {
    WiFi.mode(WIFI_AP_STA);
  } else {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(true, false);
  }
  delay(100);
  int n = WiFi.scanNetworks(false, false);
  String options;
  String seen[14];
  int seenCount = 0;

  for (int i = 0; i < n && seenCount < 14; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    bool dup = false;
    for (int j = 0; j < seenCount; j++) {
      if (seen[j] == s) { dup = true; break; }
    }
    if (dup) continue;
    seen[seenCount++] = s;

    String esc = escapeHtml(s);
    int rssi = WiFi.RSSI(i);
    options += "<option value=\"" + esc + "\"";
    if (s == wifiSsid) options += " selected";
    options += ">" + esc + " (" + String(rssi) + " dBm)</option>";
  }
  WiFi.scanDelete();
  return options;
}

void drawWifiSetupScreen(const char *statusLine) {
  tft.fillScreen(COL_INFO_BG);

  // Header bar
  tft.fillRect(0, 0, SCREEN_W, 32, COL_HEADER);
  tft.setTextColor(COL_WHITE);
  tft.setTextSize(2);
  tft.setCursor(14, 8);
  tft.print("SOILMATE WIFI SETUP");

  // Step 1 & 2 card
  tft.fillRoundRect(10, 40, 300, 86, 8, COL_CARD_BG);
  tft.drawRoundRect(10, 40, 300, 86, 8, COL_CARD_BORDER);

  tft.setTextSize(1);
  tft.setTextColor(COL_LABEL);
  tft.setCursor(20, 48);
  tft.print("1. Connect phone to this Wi-Fi hotspot:");

  tft.setTextSize(2);
  tft.setTextColor(COL_EYE_MAIN);
  tft.setCursor(20, 62);
  tft.print(apSsid);

  tft.setTextSize(1);
  tft.setTextColor(COL_LABEL);
  tft.setCursor(20, 88);
  tft.print("2. Setup page opens automatically, or visit:");

  tft.setTextSize(2);
  tft.setTextColor(COL_WHITE);
  tft.setCursor(20, 102);
  tft.print("http://192.168.4.1");

  // Pairing credentials card
  tft.fillRoundRect(10, 134, 300, 62, 8, COL_CARD_BG);
  tft.drawRoundRect(10, 134, 300, 62, 8, ST77XX_YELLOW);

  tft.setTextSize(1);
  tft.setTextColor(COL_LABEL);
  tft.setCursor(20, 142);
  tft.print("Pair this pot in the Soilmate app using:");

  tft.setTextSize(2);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(20, 158);
  tft.print("ID: ");
  tft.print(potId);

  tft.setTextColor(ST77XX_YELLOW);
  tft.setCursor(192, 158);
  tft.print("PIN:");
  tft.setCursor(192, 176);
  tft.print(pairPin);

  // Footer status bar
  tft.fillRoundRect(10, 204, 300, 28, 6, COL_CARD_BG);
  tft.setTextSize(1);
  tft.setTextColor(COL_ORANGE);
  tft.setCursor(20, 214);
  tft.print(statusLine);
}

String buildSetupPageHtml(const String &optionsHtml, const String &message) {
  String html;
  html.reserve(2400);
  html += F("<!doctype html><html><head><meta charset='utf-8'>"
            "<meta name='viewport' content='width=device-width,initial-scale=1'>"
            "<title>Soilmate Wi-Fi Setup</title>"
            "<style>"
            "body{font-family:system-ui,sans-serif;background:#f1f8e9;color:#1b5e20;margin:0;padding:16px;}"
            ".box{max-width:400px;margin:0 auto;background:#fff;border-radius:16px;padding:18px;box-shadow:0 2px 10px rgba(0,0,0,.08);}"
            "h1{font-size:20px;margin:0 0 8px;color:#2e7d32;}"
            ".pair{background:#e8f5e9;border-radius:12px;padding:12px;margin:10px 0 14px;font-size:14px;}"
            ".pair b{font-size:17px;letter-spacing:.5px;}"
            "label{display:block;font-size:13px;color:#555;margin:10px 0 4px;}"
            "select,input{width:100%;box-sizing:border-box;padding:10px;border:1px solid #a5d6a7;border-radius:10px;font-size:16px;background:#fafffa;}"
            "button{width:100%;padding:12px;border:none;border-radius:10px;font-size:15px;font-weight:700;cursor:pointer;margin-top:12px;}"
            ".pri{background:#2e7d32;color:#fff;}.sec{background:#e8f5e9;color:#2e7d32;}"
            ".hint{font-size:12px;color:#666;margin-top:6px;}.msg{background:#ffe0b2;color:#e65100;padding:8px 10px;border-radius:8px;font-size:13px;}"
            "</style></head><body><div class='box'><h1>Soilmate Wi-Fi Setup</h1>");
  html += "<div class='pair'><div>Pot ID: <b>" + escapeHtml(potId) + "</b></div>";
  html += "<div>Pairing PIN: <b>" + escapeHtml(pairPin) + "</b></div>";
  html += F("<div class='hint'>Keep these handy to pair this pot in your Soilmate app.</div></div>");
  if (message.length() > 0) {
    html += "<div class='msg'>" + escapeHtml(message) + "</div>";
  }
  html += F("<form method='POST' action='/save'>");
  html += F("<label>Choose 2.4 GHz Wi-Fi network</label><select name='ssidSelect'>");
  html += F("<option value=''>-- Select network (or type below) --</option>");
  html += optionsHtml;
  html += F("</select>");
  html += F("<label>Or type Wi-Fi name (hidden/manual)</label>");
  html += F("<input type='text' name='ssidManual' placeholder='Only needed if network is hidden'>");
  html += F("<label>Wi-Fi Password</label>");
  html += F("<input type='password' name='pass' placeholder='Leave blank if open network'>");
  html += F("<button type='submit' class='pri'>Save &amp; Connect</button></form>");
  html += F("<form method='GET' action='/rescan'><button type='submit' class='sec'>Rescan Wi-Fi Networks</button></form>");
  html += F("<form method='POST' action='/offline'><button type='submit' class='sec'>Skip (Use Offline)</button></form>");
  html += F("<p class='hint'>Note: ESP32 only connects to 2.4 GHz Wi-Fi (not 5 GHz).</p></div></body></html>");
  return html;
}

void runWifiSetupPortal() {
#if !ENABLE_FIREBASE_SYNC
  return;
#else
  Serial.printf("Setup      | Starting Captive Portal AP '%s' (http://192.168.4.1)\n", apSsid.c_str());
  pauseFirebaseSyncForSleep();

  // Wait for finger release if triggered via 5-second touch hold
  unsigned long relStart = millis();
  while (digitalRead(TOUCH_PIN) == TOUCH_ACTIVE_STATE && (millis() - relStart < 2500)) {
    delay(10);
  }

  drawWifiSetupScreen("Scanning nearby 2.4 GHz Wi-Fi networks...");
  String optionsHtml = scanWifiOptionsHtml(false);

  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apSsid.c_str());
  delay(150);
  IPAddress apIP = WiFi.softAPIP();

  DNSServer dnsServer;
  dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
  dnsServer.start(53, "*", apIP);

  WebServer server(80);
  bool done = false;
  bool savedNewWifi = false;
  unsigned long portalStart = millis();

  server.on("/", HTTP_GET, [&]() {
    portalStart = millis();
    server.send(200, "text/html", buildSetupPageHtml(optionsHtml, ""));
  });

  server.on("/rescan", HTTP_GET, [&]() {
    portalStart = millis();
    drawWifiSetupScreen("Rescanning Wi-Fi networks...");
    optionsHtml = scanWifiOptionsHtml(true);
    drawWifiSetupScreen("Tap touch button to skip (offline mode)");
    server.send(200, "text/html", buildSetupPageHtml(optionsHtml, "Wi-Fi list updated."));
  });

  server.on("/save", HTTP_POST, [&]() {
    portalStart = millis();
    String chosen = server.arg("ssidSelect");
    String manual = server.arg("ssidManual");
    chosen.trim();
    manual.trim();
    String newSsid = (manual.length() > 0) ? manual : chosen;
    String newPass = server.arg("pass");

    if (newSsid.length() == 0) {
      server.send(200, "text/html", buildSetupPageHtml(optionsHtml, "Please select or type a Wi-Fi name."));
      return;
    }

    saveWifiCredentials(newSsid, newPass);
    Serial.printf("Setup      | Saved Wi-Fi SSID '%s'\n", newSsid.c_str());

    String okHtml = "<!doctype html><html><head><meta charset='utf-8'>"
                    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
                    "<style>body{font-family:system-ui,sans-serif;background:#f1f8e9;color:#1b5e20;padding:24px;text-align:center;}"
                    ".box{max-width:380px;margin:0 auto;background:#fff;border-radius:16px;padding:20px;box-shadow:0 2px 10px rgba(0,0,0,.08);}</style>"
                    "</head><body><div class='box'><h2>Wi-Fi Saved!</h2>"
                    "<p>Your pot is now connecting to <b>" + escapeHtml(newSsid) + "</b>.</p>"
                    "<p>Open the Soilmate web app and pair using:</p>"
                    "<p><b>Pot ID: " + escapeHtml(potId) + "</b><br><b>PIN: " + escapeHtml(pairPin) + "</b></p>"
                    "<p style='color:#666;font-size:13px'>You can close this page and reconnect your phone to your normal Wi-Fi.</p>"
                    "</div></body></html>";
    server.send(200, "text/html", okHtml);
    savedNewWifi = true;
    done = true;
  });

  server.on("/offline", HTTP_POST, [&]() {
    server.send(200, "text/plain", "Continuing in offline mode. You can close this page.");
    done = true;
  });

  server.onNotFound([&]() {
    portalStart = millis();
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
  });

  server.begin();
  drawWifiSetupScreen("Tap touch button to skip (offline mode)");

  int prevTouch = digitalRead(TOUCH_PIN);
  unsigned long touchDownAt = 0;

  while (!done && (millis() - portalStart < WIFI_PORTAL_TIMEOUT_MS)) {
    dnsServer.processNextRequest();
    server.handleClient();

    // Allow skipping setup via a quick tap on the touch button
    int t = digitalRead(TOUCH_PIN);
    if (t == TOUCH_ACTIVE_STATE && prevTouch != TOUCH_ACTIVE_STATE) {
      touchDownAt = millis();
    } else if (t != TOUCH_ACTIVE_STATE && prevTouch == TOUCH_ACTIVE_STATE && touchDownAt > 0) {
      if (millis() - touchDownAt >= 40) {
        Serial.println("Setup      | Skipped via touch button.");
        done = true;
      }
      touchDownAt = 0;
    }
    prevTouch = t;
    delay(5);
  }

  if (savedNewWifi) {
    drawWifiSetupScreen("Wi-Fi saved! Connecting to network...");
    delay(1200);
  } else {
    Serial.println("Setup      | Exited setup portal.");
  }

  server.stop();
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  disconnectWiFiOff();

  // Reset touch & timers and return cleanly to Robot-Pet Face
  lastRawTouchState = stableTouchState = (TOUCH_ACTIVE_STATE == HIGH) ? LOW : HIGH;
  touchActive = false;
  longPressHandled = false;
  tareHintShown = false;
  wifiHoldHandled = false;
  lastActivityTime = millis();
  lastAnimFrameTime = millis();
  currentView = VIEW_FACE;
  tft.fillScreen(COL_BLACK);

  resumeFirebaseSyncAfterSleep(savedNewWifi);
#endif
}

// ============================================================================
// Non-Blocking Sensor Sampling (keeps Face animation smooth!)
// ============================================================================
void sampleFastSensors(unsigned long now) {
  // 1. Sample Soil Moisture (1 fast ADC read into rolling buffer)
  moistBuf[moistBufIdx] = analogRead(MOISTURE_PIN);
  moistBufIdx = (moistBufIdx + 1) % ROLLING_N;
  if (moistBufCount < ROLLING_N) moistBufCount++;

  long mSum = 0;
  for (int i = 0; i < moistBufCount; i++) mSum += moistBuf[i];
  data.moistureRaw = mSum / moistBufCount;
  data.moisturePercent = constrain(map(data.moistureRaw, DRY_VALUE, WET_VALUE, 0, 100), 0, 100);

  // 2. Sample HX711 whenever ready (~10 Hz, takes ~0.05 ms — zero stutter!)
  if (scale.isReady()) {
    long raw = scale.readRaw();
    weightBuf[weightBufIdx] = raw;
    weightBufIdx = (weightBufIdx + 1) % ROLLING_N;
    if (weightBufCount < ROLLING_N) weightBufCount++;

    long long wSum = 0;
    for (int i = 0; i < weightBufCount; i++) wSum += weightBuf[i];
    data.weightRaw = static_cast<long>(wSum / weightBufCount);
    double tared = static_cast<double>(data.weightRaw - scale.getOffset());
    data.weightGrams = tared / scale.getScale();
    data.weightOk = true;
    lastHx711SampleTime = now;
  } else if (now - lastHx711SampleTime > 2000) {
    data.weightOk = false;
  }

  publishSensorSnapshot();
}

void pollSlowSensors() {
  // DHT11B
  float h = dht.readHumidity();
  float t = dht.readTemperature();
  if (!isnan(h) && !isnan(t)) {
    data.dhtOk = true;
    data.tempC = t;
    data.humidity = h;
  } else {
    data.dhtOk = false;
  }

  // VEML7700
  if (!vemlInitialized) {
    vemlInitialized = veml.begin();
    if (vemlInitialized) {
      veml.setGain(VEML7700_GAIN_1_8);
      veml.setIntegrationTime(VEML7700_IT_100MS);
    }
  }
  if (vemlInitialized) {
    data.luxOk = true;
    data.lux = veml.readLux();
  } else {
    data.luxOk = false;
  }

  // Optional Battery Monitor
#if ENABLE_BATTERY_MONITOR
  float pinVolts = analogReadMilliVolts(BATTERY_PIN) / 1000.0f;
  float batVolts = pinVolts * BATTERY_DIVIDER_RATIO;
  if (batVolts >= 2.5f) {
    data.batteryOk = true;
    data.batteryVolts = batVolts;
    data.batteryPercent = constrain((int)(((batVolts - 3.3f) / 0.9f) * 100.0f), 0, 100);
  } else {
    data.batteryOk = false;
  }
#endif

  // Detect watering automatically — only trigger animation while on the Face view
  // (so testing/calibrating the soil sensor on the Info Panel won't kick you out)
  if (lastBaselineMoisture >= 0 && currentView == VIEW_FACE) {
    if (data.moisturePercent - lastBaselineMoisture >= WATERING_MOISTURE_JUMP) {
      manualFaceOverride = false;
      triggerWateredAnimation(true);
      forceImmediateUpload = true;
    }
  }
  lastBaselineMoisture = data.moisturePercent;

  // Auto-switch between Idle & Almost-Dead/Thirsty based on soil moisture (with hysteresis)
  if (!manualFaceOverride && faceState != FACE_WATERED) {
    if (data.moisturePercent < THIRSTY_MOISTURE_THRESHOLD) {
      if (faceState != FACE_THIRSTY) {
        faceState = FACE_THIRSTY;
        Serial.println("Face       | -> ALMOST DEAD / NEEDS WATER (moisture low!)");
      }
    } else if (faceState == FACE_THIRSTY && data.moisturePercent >= THIRSTY_RECOVER_THRESHOLD) {
      faceState = FACE_IDLE;
      Serial.println("Face       | -> Recovered to IDLE animation");
    }
  }

  publishSensorSnapshot();

  // Print compact summary to Serial Monitor
  Serial.println("-----------------------------------------------------");
  if (data.dhtOk) {
    Serial.printf("DHT22      | Temp: %.1f C  | Humidity: %.1f %%\n", data.tempC, data.humidity);
  } else {
    Serial.println("DHT22      | Error: Check GPIO 27");
  }
  Serial.printf("Moisture   | Raw: %d    | Moisture: %d %%\n", data.moistureRaw, data.moisturePercent);
  if (data.luxOk) {
    Serial.printf("VEML7700   | Light: %.1f lux\n", data.lux);
  } else {
    Serial.println("VEML7700   | Error: Check I2C (SDA=21, SCL=22)");
  }
  if (data.weightOk) {
    Serial.printf("Weight     | Raw: %ld | Weight: %.1f g (%.3f kg)\n",
                  data.weightRaw, data.weightGrams, data.weightGrams / 1000.0f);
  } else {
    Serial.println("Weight     | Error: Check HX711 (DT=25, SCK=26)");
  }
}

// ============================================================================
// Serial Commands & Capacitive Touch Sensor
// ============================================================================
void printHelp() {
  Serial.println("=====================================================");
  Serial.println("  Smart Plantpot (ESP32-WROOM-32, 320x240 ST7789)");
  Serial.printf("  Pot ID: %s  |  Pairing PIN: %s\n", potId.c_str(), pairPin.c_str());
  Serial.println("=====================================================");
  Serial.println("Touch Sensor (GPIO 33):");
  Serial.println("  Short tap      -> Switch between Face & Info Panel");
  Serial.println("  Hold 1.5s-5s   -> Tare (zero) HX711 scale");
  Serial.println("  Hold >= 5.0s   -> Open Wi-Fi Setup Captive Portal");
  Serial.println("Serial Commands:");
  Serial.println("  f         -> Show Face view");
  Serial.println("  p         -> Show Info Panel view");
  Serial.println("  i         -> Face: Idle animation (manual preview)");
  Serial.println("  b         -> Idle Event: Trigger Flying Bug now");
  Serial.println("  l         -> Idle Event: Trigger Crawling Ladybug now");
  Serial.println("  w         -> Face: Getting Watered animation (manual preview)");
  Serial.println("  d         -> Face: Almost Dead / Needs Water (manual preview)");
  Serial.println("  a         -> Face: Return to Auto moisture-based expression");
  Serial.println("  s         -> Enter Sleep mode right now (test wakeup)");
  Serial.println("  u         -> Upload sensor data to Firebase now");
  Serial.println("  wifi      -> Open Wi-Fi Setup Captive Portal");
  Serial.println("  resetwifi -> Erase saved Wi-Fi & open Setup Portal");
  Serial.println("  newpin    -> Generate a new 6-digit Pairing PIN");
  Serial.println("  id        -> Print Pot ID, Pairing PIN & Wi-Fi status");
  Serial.println("  t         -> Tare HX711 scale");
  Serial.println("  c <grams> -> Calibrate HX711 (e.g., 'c 500')");
  Serial.println("  h         -> Show this help");
}

void performTare() {
  Serial.println(">> Taring HX711... keep the scale empty.");
  // Brief on-screen notification banner
  tft.fillRoundRect(60, 95, 200, 50, 8, COL_CARD_BG);
  tft.drawRoundRect(60, 95, 200, 50, 8, ST77XX_YELLOW);
  tft.setTextColor(ST77XX_YELLOW);
  tft.setTextSize(2);
  tft.setCursor(96, 112);
  tft.print("Taring...");

  if (scale.tare(15)) {
    weightBufCount = 0;
    weightBufIdx = 0;
    Serial.println(">> Scale zeroed!");
  } else {
    Serial.println(">> HX711 not ready. Check wiring.");
  }

  // Restore current view cleanly
  if (currentView == VIEW_INFO) {
    drawInfoStaticLayout();
    updateInfoPanel();
  } else {
    tft.fillScreen(COL_BLACK);
  }
}

// ============================================================================
// Low-Power Light Sleep (Preserves HX711 tare & calibration in RAM!)
// Wakes up on:
//   1. Capacitive Touch Button (GPIO 33) -> instant hardware GPIO wakeup
//   2. Watering the plant -> silent 2s moisture check while screen stays OFF
//   3. Periodic 5-minute silent Wi-Fi upload to Firebase while screen stays OFF
// ============================================================================
int readInstantMoisturePercent(int &outRaw) {
  long sum = 0;
  for (int i = 0; i < 5; i++) {
    sum += analogRead(MOISTURE_PIN);
    delay(2);
  }
  outRaw = sum / 5;
  return constrain(map(outRaw, DRY_VALUE, WET_VALUE, 0, 100), 0, 100);
}

// Takes a fresh snapshot of all sensors and uploads to Firebase with the screen OFF
void performSilentSleepUpload() {
#if ENABLE_FIREBASE_SYNC
  if (!wifiCredentialsConfigured()) return;

  Serial.println("SleepSync  | 5-min silent wakeup -> reading sensors & uploading...");

  // 1. Power up HX711 briefly so it stabilizes while we read the other sensors
  scale.powerUp();

  UploadSnapshot snap;
  int rawMoist = 0;
  snap.moisturePercent = readInstantMoisturePercent(rawMoist);
  data.moistureRaw = rawMoist;
  data.moisturePercent = snap.moisturePercent;

  // 2. DHT22 (retry once if first read is NaN)
  float h = dht.readHumidity();
  float t = dht.readTemperature();
  if (isnan(h) || isnan(t)) {
    delay(2000);
    h = dht.readHumidity();
    t = dht.readTemperature();
  }
  if (!isnan(h) && !isnan(t)) {
    snap.dhtOk = data.dhtOk = true;
    snap.tempC = data.tempC = t;
    snap.humidity = data.humidity = h;
  }

  // 3. VEML7700 light sensor
  if (!vemlInitialized) {
    vemlInitialized = veml.begin();
    if (vemlInitialized) {
      veml.setGain(VEML7700_GAIN_1_8);
      veml.setIntegrationTime(VEML7700_IT_100MS);
    }
  }
  if (vemlInitialized) {
    snap.luxOk = data.luxOk = true;
    snap.lux = data.lux = veml.readLux();
  }

  // 4. HX711 load cell (discard 1st post-wakeup conversion, average 3, then power down)
  if (scale.waitReady(600)) {
    (void)scale.readRaw();
    long avgRaw = 0;
    if (scale.readAverage(avgRaw, 3, 500)) {
      data.weightRaw = avgRaw;
      data.weightGrams = static_cast<double>(avgRaw - scale.getOffset()) / scale.getScale();
      data.weightOk = true;
      snap.weightOk = true;
      snap.weightGrams = data.weightGrams;
    }
  }
  scale.powerDown();

  // 5. Optional battery monitor
#if ENABLE_BATTERY_MONITOR
  float pinVolts = analogReadMilliVolts(BATTERY_PIN) / 1000.0f;
  float batVolts = pinVolts * BATTERY_DIVIDER_RATIO;
  if (batVolts >= 2.5f) {
    data.batteryOk = snap.batteryOk = true;
    data.batteryVolts = batVolts;
    data.batteryPercent = snap.batteryPercent = constrain((int)(((batVolts - 3.3f) / 0.9f) * 100.0f), 0, 100);
  }
#endif

  snap.valid = true;
  publishSensorSnapshot();

  // 6. Briefly turn Wi-Fi on, upload latest + history point, then power Wi-Fi off
  if (connectWiFiBlocking(WIFI_CONNECT_TIMEOUT_MS, false)) {
    if (syncNtpTime(false)) {
      uploadReadingToFirebase(snap, true);
    }
  }
  disconnectWiFiOff();
  lastUploadUs = esp_timer_get_time(); // Always advance so failed Wi-Fi retries in 5 min instead of spinning
  Serial.println("SleepSync  | Back to light sleep.");
  Serial.flush();
#endif
}

void enterSleepMode() {
  Serial.println("System     | Inactivity timeout -> going to sleep...");

  // Start pausing Core-0 Wi-Fi sync right away so it finishes during the eye-close animation
#if ENABLE_FIREBASE_SYNC
  if (firebaseTaskHandle != nullptr) syncRequestPause = true;
#endif

  // 1. Snappy drowsy eye-close transition (~260 ms) before turning off the display
  if (currentView == VIEW_FACE && faceState == FACE_IDLE) {
    idleMood = MOOD_NORMAL;
    unsigned long animStart = millis();
    while (millis() - animStart < 260) {
      blinkAmount = smoothStep((millis() - animStart) / 260.0f);
      renderFaceFrame(millis());
    }
    blinkAmount = 1.0f;
    renderFaceFrame(millis());
    delay(100);
  }

  // 2. Power down ST7789 display, backlight, HX711, and Wi-Fi radio
  tft.fillScreen(COL_BLACK);
  digitalWrite(TFT_BLK_PIN, LOW);
  tft.enableDisplay(false);
  tft.enableSleep(true);
  scale.powerDown();
  pauseFirebaseSyncForSleep();

  // Wait for touch finger release before sleeping so we don't wake immediately
  unsigned long waitStart = millis();
  while (digitalRead(TOUCH_PIN) == TOUCH_ACTIVE_STATE && (millis() - waitStart < 2000)) {
    delay(10);
  }

  // Snapshot baseline moisture right before sleeping
  int rawNow = 0;
  int sleepBaselineMoisture = readInstantMoisturePercent(rawNow);

  int64_t sleepStartUs = esp_timer_get_time();
  int64_t nextSleepUploadUs = (lastUploadUs > 0)
      ? (lastUploadUs + (int64_t)SLEEP_UPLOAD_INTERVAL_US)
      : (sleepStartUs + (int64_t)SLEEP_UPLOAD_INTERVAL_US);
  if (nextSleepUploadUs <= sleepStartUs) {
    nextSleepUploadUs = sleepStartUs + (int64_t)SLEEP_UPLOAD_INTERVAL_US;
  }

  Serial.printf("System     | Sleeping (baseline moisture: %d%%). Tap button or water plant to wake.\n",
                sleepBaselineMoisture);
  Serial.flush();

  // 3. Configure GPIO wakeup (Capacitive Touch Button on GPIO 33)
  gpio_wakeup_enable((gpio_num_t)TOUCH_PIN,
                     (TOUCH_ACTIVE_STATE == HIGH) ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();

  bool wokeByWatering = false;

  // 4. Light-sleep loop: wakes instantly on Touch, silently every 2s for watering, and every 5 min for Firebase sync
  while (true) {
    esp_sleep_enable_timer_wakeup(SLEEP_WATER_CHECK_US);
    esp_light_sleep_start();

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    if (cause == ESP_SLEEP_WAKEUP_GPIO || digitalRead(TOUCH_PIN) == TOUCH_ACTIVE_STATE) {
      wokeByWatering = false;
      break;
    }

    // Silent timer wakeup (~10 ms with screen still OFF): check if plant was watered
    int checkRaw = 0;
    int checkPct = readInstantMoisturePercent(checkRaw);
    if (checkPct - sleepBaselineMoisture >= WATERING_MOISTURE_JUMP) {
      data.moistureRaw = checkRaw;
      data.moisturePercent = checkPct;
      lastBaselineMoisture = checkPct;
      wokeByWatering = true;
      break;
    }
    // Track slow natural drying while asleep so future watering still triggers cleanly
    if (checkPct < sleepBaselineMoisture) {
      sleepBaselineMoisture = checkPct;
    }

    // Silent 5-minute Firebase upload (screen stays OFF)
#if ENABLE_FIREBASE_SYNC
    if (wifiCredentialsConfigured() && esp_timer_get_time() >= nextSleepUploadUs) {
      performSilentSleepUpload();
      nextSleepUploadUs = esp_timer_get_time() + (int64_t)SLEEP_UPLOAD_INTERVAL_US;
      if (digitalRead(TOUCH_PIN) == TOUCH_ACTIVE_STATE) {
        wokeByWatering = false;
        break;
      }
    }
#endif
  }

  // 5. Disable sleep wakeups & restore hardware
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  gpio_wakeup_disable((gpio_num_t)TOUCH_PIN);

  scale.powerUp();
  tft.enableSleep(false);
  delay(120); // ST7789 datasheet requires 120ms after SLPOUT
  tft.enableDisplay(true);
  tft.fillScreen(COL_BLACK);
  digitalWrite(TFT_BLK_PIN, HIGH);

  // Reset rolling moisture buffer with fresh post-wake reading
  moistBufCount = 0;
  moistBufIdx = 0;
  sampleFastSensors(millis());
  resumeFirebaseSyncAfterSleep(wokeByWatering);

  // Reset timers & animation blend cleanly
  unsigned long wakeNow = millis();
  lastActivityTime = wakeNow;
  lastSensorPoll = wakeNow;
  lastHx711SampleTime = wakeNow;
  lastAnimFrameTime = wakeNow;
  manualFaceOverride = false;
  waterBlendLinear = 0.0f;
  thirstyBlendLinear = 0.0f;
  contentBlendLinear = 0.0f;
  initWaterParticles(false);
  nextBlinkTime = wakeNow + random(1800, 3800);
  nextGazeChange = wakeNow + random(1200, 2800);
  nextIdleMood = wakeNow + random(6000, 10000);
  idleEvent = EVENT_NONE;
  nextIdleEvent = wakeNow + random(10000, 18000);
  currentView = VIEW_FACE;

  if (wokeByWatering) {
    Serial.println("System     | Woke up by WATERING!");
    triggerWateredAnimation(true);
  } else {
    Serial.println("System     | Woke up by TOUCH BUTTON!");
    // Wait for wake-up tap release so it doesn't immediately flip to Info Panel
    unsigned long relStart = millis();
    while (digitalRead(TOUCH_PIN) == TOUCH_ACTIVE_STATE && (millis() - relStart < 1500)) {
      delay(10);
    }
    lastRawTouchState = stableTouchState = (TOUCH_ACTIVE_STATE == HIGH) ? LOW : HIGH;
    touchActive = false;
    longPressHandled = false;

    wateredAutoReturn = false;
    idleMood = MOOD_NORMAL;
    isBlinking = false;

    if (data.moisturePercent < THIRSTY_MOISTURE_THRESHOLD) {
      // Still critically dry -> wake straight into Almost Dead / Needs Water face
      faceState = FACE_THIRSTY;
      thirstyBlendLinear = 1.0f;
      blinkAmount = 0.0f;
      renderFaceFrame(millis());
    } else {
      // Healthy moisture -> snappy eye-open wake animation (~220 ms)
      faceState = FACE_IDLE;
      unsigned long animStart = millis();
      while (millis() - animStart < 220) {
        blinkAmount = 1.0f - smoothStep((millis() - animStart) / 220.0f);
        renderFaceFrame(millis());
      }
      blinkAmount = 0.0f;
      renderFaceFrame(millis());
    }
    lastBaselineMoisture = data.moisturePercent;
  }
}

void handleSerialCommands() {
  if (!Serial.available()) return;

  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  if (cmd.length() == 0) return;

  lastActivityTime = millis();

  if (cmd.equalsIgnoreCase("f")) {
    switchView(VIEW_FACE);
  } else if (cmd.equalsIgnoreCase("p")) {
    switchView(VIEW_INFO);
  } else if (cmd.equalsIgnoreCase("i")) {
    manualFaceOverride = true;
    faceState = FACE_IDLE;
    wateredAutoReturn = false;
    if (currentView != VIEW_FACE) switchView(VIEW_FACE);
    Serial.println("Face       | -> IDLE animation (manual)");
  } else if (cmd.equalsIgnoreCase("b")) {
    manualFaceOverride = true;
    faceState = FACE_IDLE;
    wateredAutoReturn = false;
    if (currentView != VIEW_FACE) switchView(VIEW_FACE);
    startIdleEvent(EVENT_BUG, millis());
  } else if (cmd.equalsIgnoreCase("l")) {
    manualFaceOverride = true;
    faceState = FACE_IDLE;
    wateredAutoReturn = false;
    if (currentView != VIEW_FACE) switchView(VIEW_FACE);
    startIdleEvent(EVENT_LADYBUG, millis());
  } else if (cmd.equalsIgnoreCase("w")) {
    manualFaceOverride = true;
    if (currentView != VIEW_FACE) switchView(VIEW_FACE);
    triggerWateredAnimation(false); // Stay in watered until switched back
  } else if (cmd.equalsIgnoreCase("d")) {
    manualFaceOverride = true;
    faceState = FACE_THIRSTY;
    wateredAutoReturn = false;
    if (currentView != VIEW_FACE) switchView(VIEW_FACE);
    Serial.println("Face       | -> ALMOST DEAD / NEEDS WATER (manual)");
  } else if (cmd.equalsIgnoreCase("a")) {
    manualFaceOverride = false;
    wateredAutoReturn = false;
    faceState = (data.moisturePercent < THIRSTY_MOISTURE_THRESHOLD) ? FACE_THIRSTY : FACE_IDLE;
    if (currentView != VIEW_FACE) switchView(VIEW_FACE);
    Serial.println("Face       | -> AUTO moisture mode");
  } else if (cmd.equalsIgnoreCase("s")) {
    enterSleepMode();
  } else if (cmd.equalsIgnoreCase("u")) {
    forceImmediateUpload = true;
    Serial.println("Firebase   | Queued immediate upload...");
  } else if (cmd.equalsIgnoreCase("wifi")) {
    runWifiSetupPortal();
  } else if (cmd.equalsIgnoreCase("resetwifi")) {
    clearWifiCredentials();
    runWifiSetupPortal();
  } else if (cmd.equalsIgnoreCase("newpin")) {
    regeneratePairPin();
  } else if (cmd.equalsIgnoreCase("id")) {
    Serial.printf("Identity   | Pot ID: %s | PIN: %s | Wi-Fi: %s (%s)\n",
                  potId.c_str(), pairPin.c_str(),
                  wifiSsid.length() > 0 ? wifiSsid.c_str() : "(none)",
                  wifiConnected ? "connected" : "offline");
  } else if (cmd.equalsIgnoreCase("t")) {
    performTare();
  } else if (cmd.startsWith("c ") || cmd.startsWith("C ")) {
    float knownGrams = cmd.substring(2).toFloat();
    if (knownGrams <= 0) {
      Serial.println(">> Invalid weight. Example: c 500");
      return;
    }
    long avgRaw = 0;
    if (!scale.readAverage(avgRaw, 15, 1000)) {
      Serial.println(">> HX711 not ready. Check wiring.");
      return;
    }
    double taredValue = static_cast<double>(avgRaw - scale.getOffset());
    if (fabs(taredValue) < 10.0) {
      Serial.println(">> Reading barely changed! Make sure the weight is on the load cell.");
      return;
    }
    calibrationFactor = taredValue / knownGrams;
    scale.setScale(calibrationFactor);
    Serial.printf(">> Calibrated! New calibrationFactor = %.2f\n", calibrationFactor);
    Serial.println(">> Paste this into 'calibrationFactor' at the top of the sketch.");
  } else if (cmd.equalsIgnoreCase("h")) {
    printHelp();
  } else {
    Serial.println(">> Unknown command. Send 'h' for help.");
  }
}

void handleTouch() {
  int reading = digitalRead(TOUCH_PIN);

  if (reading != lastRawTouchState) {
    lastTouchDebounce = millis();
    lastRawTouchState = reading;
  }

  if (millis() - lastTouchDebounce >= TOUCH_DEBOUNCE_MS) {
    if (reading != stableTouchState) {
      stableTouchState = reading;

      if (stableTouchState == TOUCH_ACTIVE_STATE) {
        touchActive = true;
        longPressHandled = false;
        tareHintShown = false;
        wifiHoldHandled = false;
        touchStartTime = millis();
        lastActivityTime = millis();
      } else {
        // Released: decide action based on how long it was held
        if (touchActive && !wifiHoldHandled) {
          unsigned long heldMs = millis() - touchStartTime;
          lastActivityTime = millis();
          if (heldMs >= TOUCH_LONG_PRESS_MS) {
            if (currentView == VIEW_INFO) infoViewStartTime = millis();
            performTare();
          } else {
            switchView(currentView == VIEW_FACE ? VIEW_INFO : VIEW_FACE);
          }
        }
        touchActive = false;
        longPressHandled = false;
        tareHintShown = false;
        wifiHoldHandled = false;
      }
    }
  }

  // While holding >= 1.5s, show hint banner; at >= 5.0s, open Wi-Fi Setup Captive Portal
  if (touchActive && !wifiHoldHandled) {
    unsigned long heldMs = millis() - touchStartTime;
    if (heldMs >= TOUCH_WIFI_HOLD_MS) {
      wifiHoldHandled = true;
      tareHintShown = false;
      lastActivityTime = millis();
      runWifiSetupPortal();
    } else if (heldMs >= TOUCH_LONG_PRESS_MS && !tareHintShown) {
      tareHintShown = true;
      lastActivityTime = millis();
      tft.fillRoundRect(34, 90, 252, 60, 8, COL_CARD_BG);
      tft.drawRoundRect(34, 90, 252, 60, 8, ST77XX_YELLOW);
      tft.setTextColor(ST77XX_YELLOW);
      tft.setTextSize(2);
      tft.setCursor(54, 100);
      tft.print("Release: Tare");
      tft.setTextColor(ST77XX_CYAN);
      tft.setTextSize(1);
      tft.setCursor(58, 128);
      tft.print("Keep holding (5s): Wi-Fi Setup");
    }
  }
}

// ============================================================================
// Setup & Main Loop
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(300);

  randomSeed(esp_random());

  // Capacitive touch sensor (pull-down prevents false triggers if unplugged)
  pinMode(TOUCH_PIN, (TOUCH_ACTIVE_STATE == HIGH) ? INPUT_PULLDOWN : INPUT_PULLUP);
  lastRawTouchState = stableTouchState = (TOUCH_ACTIVE_STATE == HIGH) ? LOW : HIGH;

  // Backlight ON
  pinMode(TFT_BLK_PIN, OUTPUT);
  digitalWrite(TFT_BLK_PIN, HIGH);

  // Initialize ST7789 2.4" TFT in 320x240 Landscape
  SPI.begin(TFT_SCK_PIN, -1, TFT_MOSI_PIN, TFT_CS_PIN);
#if TFT_CS_PIN >= 0
  tft.init(240, 320);
#else
  tft.init(240, 320, SPI_MODE3);
#endif
  tft.setSPISpeed(40000000); // 40 MHz SPI for smoother FPS (drop to 27000000 if wires glitch)
  tft.setRotation(3);        // Landscape 320x240 flipped 180° (use 1 for opposite orientation)
  tft.invertDisplay(false);  // Fix white background / inverted colors on this ST7789 panel

  tft.fillScreen(COL_BLACK);

  // Configure ADC
  analogReadResolution(12);
  analogSetPinAttenuation(MOISTURE_PIN, ADC_11db);
#if ENABLE_BATTERY_MONITOR
  analogSetPinAttenuation(BATTERY_PIN, ADC_11db);
#endif

  // Initialize I2C & VEML7700
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  vemlInitialized = veml.begin();
  if (vemlInitialized) {
    veml.setGain(VEML7700_GAIN_1_8);
    veml.setIntegrationTime(VEML7700_IT_100MS);
  }

  // Initialize DHT11B & HX711
  dht.begin();
  scale.begin(HX711_DT_PIN, HX711_SCK_PIN);
  scale.setScale(calibrationFactor);

  initWaterParticles(false);

  if (scale.waitReady(1500)) {
    scale.tare(10);
    lastHx711SampleTime = millis();
  }

  // Load unique Pot ID (from eFuse MAC), Pairing PIN & saved Wi-Fi from NVS
  initDeviceIdentity();

  // Take an initial sensor snapshot
  sampleFastSensors(millis());
  pollSlowSensors();
  lastSensorPoll = millis();
  lastActivityTime = millis();
  lastAnimFrameTime = millis();

  currentView = VIEW_FACE;
  faceState = (data.moisturePercent < THIRSTY_MOISTURE_THRESHOLD) ? FACE_THIRSTY : FACE_IDLE;
  thirstyBlendLinear = (faceState == FACE_THIRSTY) ? 1.0f : 0.0f;
  printHelp();

  // First boot with no saved Wi-Fi -> automatically open Captive Portal setup!
#if ENABLE_FIREBASE_SYNC
  if (!wifiCredentialsConfigured()) {
    runWifiSetupPortal();
  }
#endif
  startFirebaseSyncTask();
}

void loop() {
  handleSerialCommands();
  handleTouch();

  unsigned long now = millis();
  sampleFastSensors(now);

  // Periodic sensor readings (DHT11B, VEML7700, watering detection, Serial log)
  if (now - lastSensorPoll >= SENSOR_POLL_MS) {
    lastSensorPoll = now;
    pollSlowSensors();
  }

  // Refresh 'now' after handlers/sensors so unsigned subtraction can never underflow
  now = millis();

  // Auto-return from watered animation back to Idle (or Thirsty if still dry) after 6 seconds
  if (faceState == FACE_WATERED && wateredAutoReturn &&
      (now >= wateredStartTime) && (now - wateredStartTime >= WATERED_ANIM_DURATION_MS)) {
    faceState = (data.moisturePercent < THIRSTY_MOISTURE_THRESHOLD) ? FACE_THIRSTY : FACE_IDLE;
    wateredAutoReturn = false;
    Serial.println(faceState == FACE_THIRSTY
      ? "Face       | -> Still dry, back to NEEDS WATER"
      : "Face       | -> Back to IDLE animation");
  }

  // Auto-return from Info Panel back to Face after 30 seconds
  if (currentView == VIEW_INFO &&
      (now >= infoViewStartTime) && (now - infoViewStartTime >= INFO_TIMEOUT_MS)) {
    Serial.println("Info Panel | 30s timeout -> returning to Face");
    switchView(VIEW_FACE);
    now = millis();
  }

  // Go to low-power Light Sleep after 1 minute of inactivity (not mid-watering)
  if (faceState != FACE_WATERED &&
      (now >= lastActivityTime) && (now - lastActivityTime >= SLEEP_TIMEOUT_MS)) {
    enterSleepMode();
    return;
  }

  // Keep the "Release: Tare / Hold 5s: Wi-Fi Setup" banner visible while holding
  if (tareHintShown) {
    lastAnimFrameTime = now;
    return;
  }

  // Render active view
  if (currentView == VIEW_FACE) {
    updateFaceAnimations(now);
    renderFaceFrame(now);
  } else {
    lastAnimFrameTime = now;
    if (now - lastInfoRedraw >= INFO_REDRAW_MS) {
      lastInfoRedraw = now;
      updateInfoPanel();
    }
  }
}
