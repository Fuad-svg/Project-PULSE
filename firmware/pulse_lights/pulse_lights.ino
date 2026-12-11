// Active-high RGB LEDs. D300 starts flashing, D180 starts rapid bursts.
const int RED_1 = 2, GREEN_1 = 4, BLUE_1 = 5;
const int RED_2 = 19, GREEN_2 = 18, BLUE_2 = 21;
const int MAX_PWM = 150;
float db = -60, smoothDb = -60, phase = 0;
unsigned long received = 0, updated = 0, belowSince = 0;
bool fast = false, releasing = false, highPattern = false;
int flashStep = 0;
unsigned long flashStarted = 0;

void setup() {
  Serial.begin(115200);
  const int pins[] = {RED_1, GREEN_1, BLUE_1, RED_2, GREEN_2, BLUE_2};
  for (int pin : pins) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }

  // Test each LED 2 wire at full output in both polarities.
  // Common-cathode LEDs light on HIGH. Common-anode LEDs light on LOW.
  const int testPins[] = {18, 19, 21};
  for (int pin : testPins) {
    for (int other : testPins) digitalWrite(other, LOW);
    digitalWrite(pin, HIGH);
    delay(700);
    digitalWrite(pin, LOW);
    delay(200);

    for (int other : testPins) digitalWrite(other, HIGH);
    digitalWrite(pin, LOW);
    delay(700);
    digitalWrite(pin, HIGH);
    delay(200);
  }
  for (int pin : testPins) digitalWrite(pin, LOW);
}

void readMeter(unsigned long now) {
  static int value = 0, digits = 0;
  static bool precise = false, invalid = false;
  while (Serial.available()) {
    int ch = Serial.read();
    if (ch == '\n') {
      if (!invalid && digits && value <= (precise ? 600 : 30)) {
        db = precise ? -value / 10.0f : 2 * value - 60;
        received = now;
      }
      digits = value = 0;
      precise = invalid = false;
    } else if (ch == 'D' && !digits && !precise) {
      precise = true;
    } else if (ch >= '0' && ch <= '9' && digits < 3) {
      value = value * 10 + ch - '0';
      digits++;
    } else {
      invalid = true;
    }
  }
}

void allLightsOff() {
  analogWrite(RED_1, 0);
  analogWrite(BLUE_1, 0);
  analogWrite(RED_2, 0);
  analogWrite(BLUE_2, 0);
}

void showPoliceStep(int step, bool rapidPattern) {
  allLightsOff();
  if (!rapidPattern) {
    if (step == 0) analogWrite(RED_1, MAX_PWM);
    if (step == 2) analogWrite(BLUE_2, MAX_PWM);
  } else {
    if (step == 0 || step == 4) analogWrite(RED_1, MAX_PWM);
    if (step == 2 || step == 6) analogWrite(BLUE_2, MAX_PWM);
  }
}

void showColor(float redShare, float brightness) {
  int total = roundf(MAX_PWM * brightness);
  int red = roundf(total * redShare);
  int blue = total - red;
  // Mirror the two colours through both fades and sharp switches.
  analogWrite(RED_1, red);
  analogWrite(BLUE_1, blue);
  analogWrite(RED_2, blue);
  analogWrite(BLUE_2, red);
}

void loop() {
  unsigned long now = millis();
  readMeter(now);
  unsigned long dt = now - updated;
  if (dt < 5) return;
  updated = now;
  if (now - received >= 500) db = -60;
  smoothDb += (db - smoothDb) * dt / (130.0f + dt);
  if (!fast && db >= -30) {
    fast = true;
    releasing = false;
    highPattern = smoothDb >= -18;
    flashStarted = now;
    flashStep = 0;
  }
  if (fast) {
    if (db >= -33) {
      releasing = false;
    } else if (!releasing) {
      belowSince = now;
      releasing = true;
    } else if (now - belowSince >= 300) {
      fast = releasing = false;
    }
    if (fast) {
      bool rapidNow = highPattern
          ? smoothDb > -20
          : smoothDb >= -18;
      if (rapidNow != highPattern) {
        highPattern = rapidNow;
        flashStep = 0;
        flashStarted = now;
      }

      float drive = highPattern
          ? constrain((smoothDb + 18) / 18, 0.0f, 1.0f)
          : constrain((smoothDb + 30) / 12, 0.0f, 1.0f);
      unsigned long duration;
      int stepCount;
      if (highPattern) {
        // Rapid four-burst red-blue sequence, followed by a longer dark beat.
        duration = flashStep % 2 == 0
            ? 150 - roundf(65 * drive)
            : (flashStep == 7 ? 90 - roundf(15 * drive)
                              : 50 - roundf(15 * drive));
        stepCount = 8;
      } else {
        // Alternating red and blue flashes with a short dark interval.
        duration = flashStep % 2 == 0
            ? 220 - roundf(70 * drive)
            : 55 - roundf(10 * drive);
        stepCount = 4;
      }
      if (now - flashStarted >= duration) {
        flashStep = (flashStep + 1) % stepCount;
        flashStarted = now;
      }
      showPoliceStep(flashStep, highPattern);
      return;
    }
  }

  // Fade slowly at low levels and accelerate as the music approaches -30 dBFS.
  float activity = constrain((smoothDb + 60) / 30, 0.0f, 1.0f);
  float cycleMs = 5000 - 2500 * activity;
  phase += dt / cycleMs;
  phase -= floorf(phase);
  float redShare = 0.5f + 0.5f * cosf(6.2831853f * phase);
  float brightness = 0.18f + 0.35f * activity;
  showColor(redShare, brightness);
}
