#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <math.h>

// ============================================================================
// Pin Definitions — ESP32-WROOM-32 (30-pin), matching sketch_dec3b.ino
// ============================================================================
#define TFT_SCK_PIN   18   // SCL / SCK
#define TFT_MOSI_PIN  23   // SDA / MOSI
#define TFT_CS_PIN     5   // CS  (set to -1 if your ST7789 has no CS pin)
#define TFT_DC_PIN    16   // DC / RS / A0
#define TFT_RST_PIN   17   // RES / RST
#define TFT_BLK_PIN   19   // BLK / BL (backlight)

// Optional capacitive touch sensor (TTP223) to switch animations by tapping
#define TOUCH_PIN     33
#define TOUCH_ACTIVE_STATE HIGH

// ============================================================================
// Display & Strip Buffer Setup (320x240 Landscape, Zero-Flicker Rendering)
// ============================================================================
const int SCREEN_W = 320;
const int SCREEN_H = 240;
const int STRIP_H  = 60;   // 4 strips of 320x60 (~37.5 KB RAM -> safe on ESP32-WROOM)

Adafruit_ST7789 tft(TFT_CS_PIN, TFT_DC_PIN, TFT_RST_PIN);
GFXcanvas16 canvas(SCREEN_W, STRIP_H);

// ============================================================================
// Colors (RGB565) — Pure Black Background + Glowing Robot-Pet Palette
// ============================================================================
const uint16_t COL_BLACK      = 0x0000;
const uint16_t COL_WHITE      = 0xFFFF;
const uint16_t COL_EYE_MAIN   = 0x07F6; // Vibrant glowing mint-cyan (#00FFB0)
const uint16_t COL_EYE_WATER  = 0x27FF; // Extra bright aqua glow when watered
const uint16_t COL_LEAF_DARK  = 0x15A6; // Rich plant green
const uint16_t COL_LEAF_MAIN  = 0x27E8; // Bright sprout green
const uint16_t COL_LEAF_SHINE = 0xBFFA; // Soft mint leaf highlight
const uint16_t COL_BLUSH      = 0xF993; // Warm rosy pink cheek blush
const uint16_t COL_DROP_MAIN  = 0x06DF; // Bright cyan-blue water droplet
const uint16_t COL_DROP_LIGHT = 0x9FFF; // Pale icy splash highlight
const uint16_t COL_SPARKLE    = 0xFFE8; // Warm golden-yellow happy sparkle

// ============================================================================
// Animation State Machine
// ============================================================================
enum FaceState {
  STATE_IDLE,
  STATE_WATERED
};

FaceState currentState = STATE_IDLE;
bool autoDemoMode = false;
unsigned long stateStartTime = 0;

// --- Idle Eye Motion & Blink State ---
float gazeX = 0.0f, gazeY = 0.0f;
float targetGazeX = 0.0f, targetGazeY = 0.0f;
unsigned long nextGazeChange = 0;

// Blink progress: 0.0 = wide open, 1.0 = fully closed
float blinkAmount = 0.0f;
bool isBlinking = false;
unsigned long blinkStartTime = 0;
unsigned long nextBlinkTime = 2000;
int blinksRemaining = 0;

// Subtle idle micro-moods (occasional curious tilt or brief happy squint)
enum IdleMood { MOOD_NORMAL, MOOD_CURIOUS, MOOD_CONTENT };
IdleMood idleMood = MOOD_NORMAL;
unsigned long idleMoodEnd = 0;
unsigned long nextIdleMood = 7000;

// --- Watered Animation Particles ---
struct WaterDrop {
  float x;
  float y;
  float speed;
  float radius;
};

struct Splash {
  float x;
  float y;
  float vx;
  float vy;
  float life;   // 1.0 down to 0.0
  uint16_t color;
};

const int NUM_DROPS = 9;
const int NUM_SPLASHES = 18;
WaterDrop drops[NUM_DROPS];
Splash splashes[NUM_SPLASHES];

// Touch debounce
int lastRawTouch = LOW;
int stableTouch = LOW;
unsigned long lastTouchDebounce = 0;

// ============================================================================
// Drawing Helpers (All Y coordinates offset by yOff for strip rendering)
// ============================================================================

// Draws a smooth tapered organic leaf starting at (x0, y0)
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
  // Glossy dot highlight on leaf
  float ht = 0.45f;
  int hx = (int)(x0 + ht * len * ca);
  int hy = (int)(y0 + ht * len * sa) - 2 - yOff;
  g.fillCircle(hx, hy, max(1, (int)(wid * 0.25f)), highlight);
}

// Draws the little potted-plant sprout at top-center of the face
void drawSprout(Adafruit_GFX &g, int yOff, float cx, float baseY, float sway, float perkiness) {
  // Small curved stem
  for (int i = 0; i <= 10; i++) {
    float t = (float)i / 10.0f;
    float sx = cx + sinf(t * 1.4f) * sway * 4.5f;
    float sy = baseY - t * (16.0f + perkiness * 4.0f);
    g.fillCircle((int)sx, (int)sy - yOff, 3, COL_LEAF_DARK);
  }

  float tipX = cx + sinf(1.4f) * sway * 4.5f;
  float tipY = baseY - (16.0f + perkiness * 4.0f);

  // Left & Right leaves (perk up higher when watered!)
  float spread = 0.35f + perkiness * 0.22f;
  float leafLen = 22.0f + perkiness * 4.0f;
  float leafWid = 7.5f + perkiness * 1.2f;

  // Left leaf points upper-left, Right leaf points upper-right (both arch upward)
  drawLeaf(g, yOff, tipX - 1, tipY + 1, -3.14159f + spread + sway * 0.12f,
           leafLen, leafWid, -1.0f, COL_LEAF_MAIN, COL_LEAF_SHINE);
  drawLeaf(g, yOff, tipX + 1, tipY + 1, -spread + sway * 0.12f,
           leafLen, leafWid,  1.0f, COL_LEAF_MAIN, COL_LEAF_SHINE);
}

// Draws one standard robot-pet rounded-rectangle eye with blink & glossy highlight
void drawRobotEye(Adafruit_GFX &g, int yOff, int cx, int cy, int w, int h,
                  float blink, float gx, float gy, uint16_t color) {
  int curH = (int)(h * (1.0f - blink * 0.92f));
  if (curH < 6) curH = 6;

  int r = min(22, min(w, curH) / 2);
  int x0 = cx - w / 2;
  int y0 = cy - curH / 2 - yOff;

  g.fillRoundRect(x0, y0, w, curH, r, color);

  // Glossy specular shine (only visible when eye isn't nearly shut)
  if (curH > 26) {
    int shineX = cx - w / 4 + (int)(gx * 0.25f);
    int shineY = cy - curH / 4 + (int)(gy * 0.25f) - yOff;
    g.fillCircle(shineX, shineY, 6, COL_WHITE);
    g.fillCircle(shineX + 10, shineY + 7, 3, COL_WHITE);
  }
}

// Draws a joyful thick curved happy arc eye (^ ^)
void drawHappyArcEye(Adafruit_GFX &g, int yOff, int cx, int cy, int radius, int thickness, uint16_t color) {
  // Outer glowing circle
  g.fillCircle(cx, cy - yOff, radius, color);
  // Inner black cutout shifted slightly down to make a sleek curved arch
  g.fillCircle(cx, cy + 5 - yOff, radius - thickness, COL_BLACK);
  // Cut off bottom half cleanly
  g.fillRect(cx - radius - 2, cy + 4 - yOff, radius * 2 + 4, radius + 6, COL_BLACK);
  // Cute rounded caps at left and right tips of the arch
  int capR = thickness / 2;
  int capOffset = radius - capR;
  g.fillCircle(cx - capOffset, cy + 4 - yOff, capR, color);
  g.fillCircle(cx + capOffset, cy + 4 - yOff, capR, color);
}

// Draws rosy glowing blush cheeks
void drawBlush(Adafruit_GFX &g, int yOff, int lx, int rx, int y) {
  g.fillRoundRect(lx - 15, y - 7 - yOff, 30, 14, 7, COL_BLUSH);
  g.fillRoundRect(rx - 15, y - 7 - yOff, 30, 14, 7, COL_BLUSH);
}

// Draws a cute glowing teardrop water droplet
void drawWaterDrop(Adafruit_GFX &g, int yOff, float x, float y, float r) {
  int ix = (int)x;
  int iy = (int)y - yOff;
  int ir = (int)r;
  g.fillCircle(ix, iy, ir, COL_DROP_MAIN);
  g.fillTriangle(ix - ir, iy - 1, ix + ir, iy - 1, ix, iy - (int)(r * 2.2f), COL_DROP_MAIN);
  // Tiny glossy highlight
  g.fillCircle(ix - ir / 3, iy, max(1, ir / 3), COL_WHITE);
}

// Draws a tiny 4-point twinkling star sparkle
void drawSparkle(Adafruit_GFX &g, int yOff, int x, int y, int size, uint16_t color) {
  if (size <= 0) return;
  int sy = y - yOff;
  g.fillRect(x - size, sy - 1, size * 2 + 1, 3, color);
  g.fillRect(x - 1, sy - size, 3, size * 2 + 1, color);
}

// ============================================================================
// Particle Management (for Getting Watered Animation)
// ============================================================================
void spawnSplash(float x, float y, int count) {
  int spawned = 0;
  for (int i = 0; i < NUM_SPLASHES && spawned < count; i++) {
    if (splashes[i].life <= 0.0f) {
      float ang = -0.35f - (random(0, 240) / 100.0f); // upward arc
      float spd = 1.8f + (random(0, 25) / 10.0f);
      splashes[i].x = x;
      splashes[i].y = y;
      splashes[i].vx = cosf(ang) * spd;
      splashes[i].vy = sinf(ang) * spd - 1.2f;
      splashes[i].life = 1.0f;
      splashes[i].color = (random(0, 2) == 0) ? COL_DROP_LIGHT : COL_DROP_MAIN;
      spawned++;
    }
  }
}

void initWaterParticles() {
  for (int i = 0; i < NUM_DROPS; i++) {
    // Keep drops distributed across left, center-top, and right
    drops[i].x = random(18, SCREEN_W - 18);
    drops[i].y = -random(10, 220);
    drops[i].speed = 3.8f + (random(0, 28) / 10.0f);
    drops[i].radius = 4.0f + (random(0, 30) / 10.0f);
  }
  for (int i = 0; i < NUM_SPLASHES; i++) {
    splashes[i].life = 0.0f;
  }
}

void updateWaterParticles() {
  for (int i = 0; i < NUM_DROPS; i++) {
    drops[i].y += drops[i].speed;

    // Splash softly if a droplet hits the sprout at top center or the bottom
    bool hitSprout = (drops[i].y > 32 && drops[i].y < 46 && fabsf(drops[i].x - 160) < 28);
    bool hitBottom = (drops[i].y > SCREEN_H - 12);

    if (hitSprout || hitBottom) {
      spawnSplash(drops[i].x, drops[i].y, hitSprout ? 3 : 4);
      drops[i].x = random(18, SCREEN_W - 18);
      drops[i].y = -random(12, 90);
      drops[i].speed = 3.8f + (random(0, 28) / 10.0f);
      drops[i].radius = 4.0f + (random(0, 30) / 10.0f);
    }
  }

  for (int i = 0; i < NUM_SPLASHES; i++) {
    if (splashes[i].life > 0.0f) {
      splashes[i].x += splashes[i].vx;
      splashes[i].y += splashes[i].vy;
      splashes[i].vy += 0.28f; // gravity
      splashes[i].life -= 0.07f;
    }
  }
}

// ============================================================================
// Animation Update Logic
// ============================================================================
void setState(FaceState newState) {
  currentState = newState;
  stateStartTime = millis();
  if (newState == STATE_WATERED) {
    initWaterParticles();
    Serial.println("Face -> GETTING WATERED animation");
  } else {
    idleMood = MOOD_NORMAL;
    Serial.println("Face -> IDLE animation");
  }
}

void updateIdleAnimation(unsigned long now) {
  // Smoothly move eyes toward target gaze
  gazeX += (targetGazeX - gazeX) * 0.14f;
  gazeY += (targetGazeY - gazeY) * 0.14f;

  if (now >= nextGazeChange) {
    int choice = random(0, 6);
    if (choice <= 1) {
      targetGazeX = 0;  targetGazeY = 0;   // Center
    } else if (choice == 2) {
      targetGazeX = -16; targetGazeY = -3; // Look left
    } else if (choice == 3) {
      targetGazeX = 16;  targetGazeY = -3; // Look right
    } else if (choice == 4) {
      targetGazeX = -10; targetGazeY = -10; // Glance up-left
    } else {
      targetGazeX = 10;  targetGazeY = 6;   // Glance down-right
    }
    nextGazeChange = now + random(1800, 4200);
  }

  // Natural blinking (with occasional double-blink)
  if (!isBlinking && now >= nextBlinkTime) {
    isBlinking = true;
    blinkStartTime = now;
    if (blinksRemaining == 0 && random(0, 4) == 0) {
      blinksRemaining = 1; // trigger a cute double blink!
    }
  }

  if (isBlinking) {
    const float blinkDur = 170.0f;
    float p = (float)(now - blinkStartTime) / blinkDur;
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

  // Occasional micro-expression so idle feels truly alive
  if (idleMood != MOOD_NORMAL && now >= idleMoodEnd) {
    idleMood = MOOD_NORMAL;
  } else if (idleMood == MOOD_NORMAL && now >= nextIdleMood) {
    idleMood = (random(0, 2) == 0) ? MOOD_CONTENT : MOOD_CURIOUS;
    idleMoodEnd = now + random(1400, 2200);
    nextIdleMood = now + random(7000, 12000);
  }
}

// ============================================================================
// Scene Renderer (Called per 60px strip into offscreen GFXcanvas16)
// ============================================================================
void drawScene(Adafruit_GFX &g, int yOff, unsigned long now) {
  float t = now / 1000.0f;

  if (currentState == STATE_IDLE) {
    // Gentle breathing float & leaf sway
    float bobY = sinf(t * 1.9f) * 3.0f;
    float sway = sinf(t * 1.5f);

    // 1. Potted-plant sprout at top center
    drawSprout(g, yOff, 160.0f + gazeX * 0.12f, 50.0f + bobY * 0.5f, sway, 0.0f);

    // 2. Robot-pet eyes (centered cleanly with no mouth)
    int leftEyeX  = 98  + (int)gazeX;
    int rightEyeX = 222 + (int)gazeX;
    int eyeY      = 140 + (int)(gazeY + bobY);

    if (idleMood == MOOD_CONTENT) {
      // Brief cozy happy squint!
      drawHappyArcEye(g, yOff, leftEyeX,  eyeY + 8, 36, 12, COL_EYE_MAIN);
      drawHappyArcEye(g, yOff, rightEyeX, eyeY + 8, 36, 12, COL_EYE_MAIN);
      drawBlush(g, yOff, leftEyeX - 34, rightEyeX + 34, eyeY + 34);
    } else {
      // Subtle 3D perspective width/height shift when looking left or right
      int leftW  = 72 - (int)(gazeX * 0.25f);
      int rightW = 72 + (int)(gazeX * 0.25f);
      int leftH  = 86;
      int rightH = 86;

      if (idleMood == MOOD_CURIOUS) {
        // Playful curious tilt (one eye slightly wider & taller)
        leftH -= 12;
        rightH += 6;
      }

      drawRobotEye(g, yOff, leftEyeX,  eyeY, leftW,  leftH,  blinkAmount, gazeX, gazeY, COL_EYE_MAIN);
      drawRobotEye(g, yOff, rightEyeX, eyeY, rightW, rightH, blinkAmount, gazeX, gazeY, COL_EYE_MAIN);
    }

  } else {
    // === STATE_WATERED: Joyful, Perky & Refreshing! ===
    float bounce = fabsf(sinf(t * 7.5f));        // Happy bouncy rhythm
    float faceBob = -bounce * 7.0f;
    float sway = sinf(t * 9.0f) * 1.4f;          // Excited leaf wiggle

    // 1. Excited perky sprout drinking water
    drawSprout(g, yOff, 160.0f, 50.0f + faceBob * 0.6f, sway, 0.7f + bounce * 0.3f);

    // 2. Big joyful squinting eyes (^  ^)
    int leftEyeX  = 96;
    int rightEyeX = 224;
    int eyeY      = 148 + (int)faceBob;
    drawHappyArcEye(g, yOff, leftEyeX,  eyeY, 38, 13, COL_EYE_WATER);
    drawHappyArcEye(g, yOff, rightEyeX, eyeY, 38, 13, COL_EYE_WATER);

    // 3. Glowing rosy cheeks
    drawBlush(g, yOff, 54, 266, 176 + (int)faceBob);

    // 4. Twinkling happy sparkles near the cheeks/sprout
    int sp1 = (int)(fabsf(sinf(t * 6.0f)) * 7.0f);
    int sp2 = (int)(fabsf(cosf(t * 5.2f + 1.1f)) * 6.0f);
    drawSparkle(g, yOff, 42,  76, sp1, COL_SPARKLE);
    drawSparkle(g, yOff, 278, 84, sp2, COL_SPARKLE);
    drawSparkle(g, yOff, 268, 206, sp1 - 1, COL_SPARKLE);

    // 5. Foreground falling water droplets
    for (int i = 0; i < NUM_DROPS; i++) {
      drawWaterDrop(g, yOff, drops[i].x, drops[i].y, drops[i].radius);
    }

    // 6. Splash particles
    for (int i = 0; i < NUM_SPLASHES; i++) {
      if (splashes[i].life > 0.0f) {
        int r = max(1, (int)(splashes[i].life * 3.5f));
        g.fillCircle((int)splashes[i].x, (int)splashes[i].y - yOff, r, splashes[i].color);
      }
    }
  }
}

void renderFrame(unsigned long now) {
  for (int strip = 0; strip < SCREEN_H / STRIP_H; strip++) {
    int yOff = strip * STRIP_H;
    canvas.fillScreen(COL_BLACK);
    drawScene(canvas, yOff, now);
    tft.drawRGBBitmap(0, yOff, canvas.getBuffer(), SCREEN_W, STRIP_H);
  }
}

// ============================================================================
// Controls: Serial Monitor + Capacitive Touch Sensor
// ============================================================================
void printHelp() {
  Serial.println("===========================================");
  Serial.println("  Robot-Pet Plant Face (320x240 ST7789)");
  Serial.println("===========================================");
  Serial.println("Serial Commands (115200 baud):");
  Serial.println("  1 or i -> Idle animation");
  Serial.println("  2 or w -> Getting Watered animation");
  Serial.println("  a      -> Toggle Auto-Demo (cycles both)");
  Serial.println("Or tap the Touch Sensor (GPIO 33) to toggle!");
}

void handleSerial() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  if (cmd.length() == 0) return;

  if (cmd.equalsIgnoreCase("1") || cmd.equalsIgnoreCase("i")) {
    autoDemoMode = false;
    setState(STATE_IDLE);
  } else if (cmd.equalsIgnoreCase("2") || cmd.equalsIgnoreCase("w")) {
    autoDemoMode = false;
    setState(STATE_WATERED);
  } else if (cmd.equalsIgnoreCase("a")) {
    autoDemoMode = !autoDemoMode;
    Serial.println(autoDemoMode ? "Auto-Demo -> ON" : "Auto-Demo -> OFF");
    stateStartTime = millis();
  } else {
    printHelp();
  }
}

void handleTouch() {
  int reading = digitalRead(TOUCH_PIN);
  if (reading != lastRawTouch) {
    lastTouchDebounce = millis();
    lastRawTouch = reading;
  }
  if (millis() - lastTouchDebounce >= 40) {
    if (reading != stableTouch) {
      stableTouch = reading;
      if (stableTouch == TOUCH_ACTIVE_STATE) {
        autoDemoMode = false;
        setState(currentState == STATE_IDLE ? STATE_WATERED : STATE_IDLE);
      }
    }
  }
}

// ============================================================================
// Setup & Loop
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(300);

  randomSeed(esp_random());

  pinMode(TOUCH_PIN, (TOUCH_ACTIVE_STATE == HIGH) ? INPUT_PULLDOWN : INPUT_PULLUP);
  lastRawTouch = stableTouch = (TOUCH_ACTIVE_STATE == HIGH) ? LOW : HIGH;

  // Turn on ST7789 backlight
  pinMode(TFT_BLK_PIN, OUTPUT);
  digitalWrite(TFT_BLK_PIN, HIGH);

  // Initialize ST7789 in 320x240 Landscape
  SPI.begin(TFT_SCK_PIN, -1, TFT_MOSI_PIN, TFT_CS_PIN);
#if TFT_CS_PIN >= 0
  tft.init(240, 320);
#else
  tft.init(240, 320, SPI_MODE3);
#endif
  tft.setSPISpeed(40000000); // 40 MHz SPI for smooth animation (lower to 20000000 if wires are long)
  tft.setRotation(3);        // Landscape 320x240 flipped 180° (use 1 for opposite orientation)
  tft.invertDisplay(false);  // Fix white background / inverted colors on this ST7789 panel

  tft.fillScreen(COL_BLACK);

  if (canvas.getBuffer() == nullptr) {
    Serial.println("ERROR: Failed to allocate strip canvas!");
  }

  initWaterParticles();
  setState(STATE_IDLE);
  printHelp();
}

void loop() {
  unsigned long now = millis();

  handleSerial();
  handleTouch();

  // Optional auto-demo cycling (8s Idle -> 5s Getting Watered)
  if (autoDemoMode) {
    if (currentState == STATE_IDLE && (now - stateStartTime >= 8000)) {
      setState(STATE_WATERED);
    } else if (currentState == STATE_WATERED && (now - stateStartTime >= 5000)) {
      setState(STATE_IDLE);
    }
  }

  if (currentState == STATE_IDLE) {
    updateIdleAnimation(now);
  } else {
    updateWaterParticles();
  }

  renderFrame(now);
}
