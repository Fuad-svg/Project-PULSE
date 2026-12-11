// Four dBFS-controlled light patterns, from a slow fade to rapid bursts.
const int RED_1 = 2, GREEN_1 = 4, BLUE_1 = 5;
const int RED_2 = 19, GREEN_2 = 18, BLUE_2 = 21;
const int MAX_PWM = 150;
float db = -60, smoothDb = -60, phase = 0;
unsigned long received = 0, updated = 0, belowSince = 0;
int lightMode = 0;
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
  analogWrite(GREEN_1, 0);
  analogWrite(BLUE_1, 0);
  analogWrite(RED_2, 0);
  analogWrite(GREEN_2, 0);
  analogWrite(BLUE_2, 0);
}

void showPoliceStep(int mode, int step) {
  allLightsOff();
  if (mode == 4) {
    if (step == 0 || step == 2) {
      analogWrite(RED_1, MAX_PWM);
      analogWrite(RED_2, MAX_PWM);
    }
    if (step == 1 || step == 3) {
      analogWrite(BLUE_1, MAX_PWM);
      analogWrite(BLUE_2, MAX_PWM);
    }
    return;
  }
  if (step == 0 || (mode == 3 && step == 4)) {
    analogWrite(RED_1, MAX_PWM);
    analogWrite(RED_2, MAX_PWM);
  }
  if (step == 2 || (mode == 3 && step == 6)) {
    analogWrite(BLUE_1, MAX_PWM);
    analogWrite(BLUE_2, MAX_PWM);
  }
}

void showColor(float redShare, float brightness) {
  // Both LEDs share each colour and fade together between red and blue.
  allLightsOff();
  float redLevel = constrain((redShare - 0.5f) * 2.0f, 0.0f, 1.0f);
  float blueLevel = constrain((0.5f - redShare) * 2.0f, 0.0f, 1.0f);
  int red = roundf(MAX_PWM * brightness * redLevel);
  int blue = roundf(MAX_PWM * brightness * blueLevel);
  analogWrite(RED_1, red);
  analogWrite(RED_2, red);
  analogWrite(BLUE_1, blue);
  analogWrite(BLUE_2, blue);
}

void loop() {
  unsigned long now = millis();
  readMeter(now);
  unsigned long dt = now - updated;
  if (dt < 5) return;
  updated = now;
  if (now - received >= 500) db = -60;
  smoothDb += (db - smoothDb) * dt / (130.0f + dt);

  int requestedMode = 0;
  if (smoothDb >= -45) requestedMode = 1;
  if (smoothDb >= -36) requestedMode = 2;
  if (smoothDb >= -30) requestedMode = 3;
  if (smoothDb >= -18) requestedMode = 4;
  if (requestedMode != lightMode) {
    lightMode = requestedMode;
    flashStep = 0;
    flashStarted = now;
  }

  if (lightMode > 0) {
    float drive;
    unsigned long duration;
    int stepCount = 4;

    if (lightMode == 1) {
      // Slow alternating red and blue flashes from -45 to -30 dBFS.
      drive = constrain((smoothDb + 45) / 15, 0.0f, 1.0f);
      duration = flashStep % 2 == 0
          ? 360 - roundf(90 * drive)
          : (flashStep == 3 ? 200 : 120);
    } else if (lightMode == 2) {
      // Faster alternating flashes from -36 to -30 dBFS.
      drive = constrain((smoothDb + 36) / 6, 0.0f, 1.0f);
      duration = flashStep % 2 == 0
          ? 220 - roundf(50 * drive)
          : 55 - roundf(10 * drive);
    } else if (lightMode == 3) {
      // Double red-blue bursts from -30 to -18 dBFS.
      drive = constrain((smoothDb + 30) / 12, 0.0f, 1.0f);
      duration = flashStep % 2 == 0
          ? 150 - roundf(40 * drive)
          : (flashStep == 7 ? 90 - roundf(15 * drive)
                            : 50 - roundf(10 * drive));
      stepCount = 8;
    } else {
      // High-speed red-blue chase from -18 to 0 dBFS.
      drive = constrain((smoothDb + 18) / 18, 0.0f, 1.0f);
      duration = flashStep == 4
          ? 180 - roundf(60 * drive)
          : 115 - roundf(35 * drive);
      stepCount = 5;
    }

    if (now - flashStarted >= duration) {
      flashStep = (flashStep + 1) % stepCount;
      flashStarted = now;
    }
    showPoliceStep(lightMode, flashStep);
    return;
  }

  // At -60 dBFS the LEDs still fade slowly between red and blue.
  float activity = constrain((smoothDb + 60) / 15, 0.0f, 1.0f);
  float cycleMs = 6000 - 3000 * activity;
  phase += dt / cycleMs;
  phase -= floorf(phase);
  float redShare = 0.5f + 0.5f * cosf(6.2831853f * phase);
  float brightness = 0.20f + 0.32f * activity;
  showColor(redShare, brightness);
}
