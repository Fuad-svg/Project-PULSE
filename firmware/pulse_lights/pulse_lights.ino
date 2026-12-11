// Active-high RGB outputs. USB messages are bass levels 0..30, one per line.
const int RED = 2, GREEN = 4, BLUE = 5;
int level = 0, value = 0, digits = 0;
bool invalid = false, fast = false, redPhase = true;
unsigned long received = 0, switched = 0, updated = 0;
float energy = 0;

void setup() {
  Serial.begin(115200);
  const int pins[] = {RED, GREEN, BLUE};
  for (int pin : pins) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

void loop() {
  unsigned long now = millis();
  while (Serial.available()) {
    int ch = Serial.read();
    if (ch == '\n') {
      if (!invalid && digits > 0 && value <= 30) {
        level = value;
        received = now;
      }
      digits = value = 0;
      invalid = false;
    } else if (ch >= '0' && ch <= '9' && digits < 2) {
      value = 10 * value + ch - '0';
      digits++;
    } else {
      invalid = true;
    }
  }

  unsigned long dt = now - updated;
  if (dt < 10) return;
  updated = now;
  if (now - received > 500) level = 0;
  energy += (level - energy) * (1.0f - expf(-static_cast<float>(dt) / 1800.0f));
  if (energy >= 19) fast = true;
  if (energy <= 15) fast = false;
  if (now - switched >= (fast ? 200UL : 800UL)) {
    redPhase = !redPhase;
    switched = now;
  }
  int brightness = 255 * level * level / 900;
  analogWrite(RED, redPhase ? brightness : 0);
  analogWrite(BLUE, redPhase ? 0 : brightness);
}
