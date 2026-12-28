// HX711 5kg Load Cell Test & Calibration — ESP32-WROOM-32 (30-pin)
// Matches the wiring in sketch_dec3b.ino (DT = GPIO 25, SCK = GPIO 26)
#define HX711_DT_PIN  25   // Data pin (DT / DOUT)
#define HX711_SCK_PIN 26   // Clock pin (SCK / CLK)

// Starting calibration factor for a typical 5kg load cell (~400 to 450 counts/gram).
// After calibrating via Serial Monitor ("c <grams>"), paste your value here!
float calibrationFactor = 420.0f;

// Lightweight built-in HX711 driver (Channel A, Gain 128) — avoids library conflicts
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
      pinMode(dtPin, INPUT);
      digitalWrite(sckPin, LOW);
    }

    bool waitReady(unsigned long timeoutMs = 500) {
      unsigned long start = millis();
      while (digitalRead(dtPin) != LOW) {
        if (millis() - start >= timeoutMs) return false;
        delay(1);
      }
      return true;
    }

    long readRaw() {
      uint32_t raw = 0;
      for (int i = 0; i < 24; i++) {
        portENTER_CRITICAL(&hx711Mux);
        digitalWrite(sckPin, HIGH);
        delayMicroseconds(1);
        raw = (raw << 1) | (digitalRead(dtPin) ? 1UL : 0UL);
        digitalWrite(sckPin, LOW);
        portEXIT_CRITICAL(&hx711Mux);
        delayMicroseconds(1);
      }

      // 25th pulse selects Channel A, Gain 128 for next conversion
      portENTER_CRITICAL(&hx711Mux);
      digitalWrite(sckPin, HIGH);
      delayMicroseconds(1);
      digitalWrite(sckPin, LOW);
      portEXIT_CRITICAL(&hx711Mux);
      delayMicroseconds(1);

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

    float getScale() const { return scaleFactor; }
    long getOffset() const { return offset; }
};

LoadCellHX711 scale;

void printHelp() {
  Serial.println("Commands (type in Serial Monitor & press Enter):");
  Serial.println("  t         -> Tare (zero the scale with nothing on it)");
  Serial.println("  c <grams> -> Calibrate with a known weight (e.g., 'c 500' for 500g)");
  Serial.println("  h         -> Show this help menu");
}

void handleSerialCommands() {
  if (!Serial.available()) return;

  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  if (cmd.length() == 0) return;

  if (cmd.equalsIgnoreCase("t")) {
    Serial.println(">> Taring... keep the scale empty.");
    if (scale.tare(15)) {
      Serial.println(">> Scale zeroed!");
    } else {
      Serial.println(">> HX711 not ready. Check wiring.");
    }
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
      Serial.println(">> Reading barely changed! Make sure the weight is on the load cell and it can flex.");
      return;
    }
    calibrationFactor = taredValue / knownGrams;
    scale.setScale(calibrationFactor);

    Serial.print(">> Calibrated! New calibrationFactor = ");
    Serial.println(calibrationFactor, 2);
    Serial.println(">> Paste this number into 'calibrationFactor' at the top of the sketch to save it.");
  } else if (cmd.equalsIgnoreCase("h")) {
    printHelp();
  } else {
    Serial.println(">> Unknown command. Send 'h' for help.");
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

  Serial.println("=== HX711 5kg Load Cell Test (ESP32-WROOM-32 30-pin) ===");

  scale.begin(HX711_DT_PIN, HX711_SCK_PIN);
  scale.setScale(calibrationFactor);

  if (!scale.waitReady(2000)) {
    Serial.println("ERROR: HX711 not detected! Check VCC (3.3V), GND, DT (GPIO 25), and SCK (GPIO 26).");
  } else {
    Serial.println("Taring scale... make sure nothing is on the load cell.");
    delay(1000);
    if (scale.tare(15)) {
      Serial.println("Ready!");
    }
  }

  printHelp();
  Serial.println("--------------------------------------------------------");
}

void loop() {
  handleSerialCommands();

  long rawValue = 0;
  if (scale.readAverage(rawValue, 5, 500)) {
    double taredValue = static_cast<double>(rawValue - scale.getOffset());
    float grams = taredValue / scale.getScale();

    Serial.print("Raw: ");
    Serial.print(rawValue);
    Serial.print(" | Tared: ");
    Serial.print(taredValue, 0);
    Serial.print(" | Weight: ");
    Serial.print(grams, 1);
    Serial.print(" g (");
    Serial.print(grams / 1000.0f, 3);
    Serial.println(" kg)");
  } else {
    Serial.println("HX711 | Error: Sensor not ready! Check wiring.");
  }

  delay(200);
}
