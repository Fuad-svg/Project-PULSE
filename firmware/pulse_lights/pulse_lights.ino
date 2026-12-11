// Active-high RGB LEDs. D180 means -18.0 dBFS. Also accept v1 bars.
const int RED_1 = 2, GREEN_1 = 4, BLUE_1 = 5;
const int RED_2 = 19, GREEN_2 = 18, BLUE_2 = 21;
const int MAX_PWM = 150;
const unsigned long MIN_COLOR_MS = 200;
float db = -60, smoothDb = -60, phase = 0, intensity = 0;
unsigned long received = 0, updated = 0, switched = 0, belowSince = 0;
bool fast = false, releasing = false, redPhase = true;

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
  if (db < -50) {
    fast = releasing = false;
    intensity = 0;
    smoothDb = -50;
    showColor(0, 0);
    return;
  }

  smoothDb += (db - smoothDb) * dt / (130.0f + dt);
  if (!fast && db >= -18) {
    fast = true;
    switched = now;
    redPhase = phase < 0.25f || phase >= 0.75f;
  }
  if (fast) {
    if (db >= -21) {
      releasing = false;
    } else if (!releasing) {
      belowSince = now;
      releasing = true;
    } else if (now - belowSince >= 300) {
      fast = releasing = false;
      intensity = 1;
    }
    if (fast) {
      // 300 ms at -18 dBFS, 200 ms at -8 dBFS and louder.
      float drive = constrain((smoothDb + 18) / 10, 0.0f, 1.0f);
      unsigned long interval = MIN_COLOR_MS + roundf(100 * (1 - drive));
      if (now - switched >= interval) {
        redPhase = !redPhase;
        switched = now;
      }
      phase = redPhase ? 0.0f : 0.5f;
      showColor(redPhase ? 1 : 0, 1);
      return;
    }
  }

  // Accumulate phase so changing speed never jumps to another color.
  float fade = constrain((smoothDb + 50) / 18, 0.0f, 1.0f);
  float pulse = constrain((smoothDb + 32) / 14, 0.0f, 1.0f);
  float cycleMs = 4000 - 2400 * fade - 900 * pulse;
  phase += dt / cycleMs;
  phase -= floorf(phase);
  float redShare = 0.5f + 0.5f * cosf(6.2831853f * phase);
  float hit = constrain((db + 32) / 14, 0.0f, 1.0f);
  float target = 0.12f + 0.33f * fade + 0.55f * hit;
  float response = target > intensity ? 30 : 160;
  intensity += (target - intensity) * dt / (response + dt);
  showColor(redShare, intensity);
}
