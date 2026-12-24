// Project 4: parking sensor.
// The closer your hand gets, the faster the blue LED blinks.
// Wiring: VCC -> 3V3, GND -> GND, Trig -> 26, Echo -> 27

const int TRIG_PIN = 26;
const int ECHO_PIN = 27;
const int LED_PIN = 2;

int lastPrinted = -100;

// Send a sound pulse and time the echo. Returns centimetres, or -1 if no echo.
int readDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  if (duration == 0) return -1;
  return duration / 58;        // Sound goes there and back: 58 us per cm
}

void setup() {
  Serial.begin(115200);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  delay(1000);
  Serial.println("\nReady! Move your hand in front of the sensor.");
}

void loop() {
  int cm = readDistance();

  // Print only when the distance really changes
  if (abs(cm - lastPrinted) >= 3) {
    if (cm < 0) Serial.println("No echo");
    else Serial.printf("Distance: %d cm\n", cm);
    lastPrinted = cm;
  }

  if (cm < 0 || cm > 50) {             // Nothing near: LED off
    digitalWrite(LED_PIN, LOW);
    delay(100);
  } else if (cm <= 5) {                // Very close: LED stays on
    digitalWrite(LED_PIN, HIGH);
    delay(60);
  } else {                             // Closer = faster blinking
    int wait = cm * 10;
    digitalWrite(LED_PIN, HIGH);
    delay(wait);
    digitalWrite(LED_PIN, LOW);
    delay(wait);
  }
}
