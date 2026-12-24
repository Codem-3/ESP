// Project 2: a touch lamp.
// Touch pin 4 (marked 4 or D4) to turn the blue LED on, touch again to turn it off.
// Do not touch the board while it starts: it is learning the "not touched" value.

const int TOUCH_PIN = 4;
const int LED_PIN = 2;

int normalValue = 0;      // Reading when nobody is touching
int threshold = 0;        // A reading below this means "touched"
bool lampOn = false;      // Remembers if the lamp is on
bool wasTouched = false;  // What we saw last time
int count = 0;            // How many times you touched the pin

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(LED_PIN, OUTPUT);

  // Take 50 readings and use the average as the normal value
  long total = 0;
  for (int i = 0; i < 50; i++) {
    total += touchRead(TOUCH_PIN);
    delay(10);
  }
  normalValue = total / 50;
  threshold = normalValue * 85 / 100;  // 85% of normal

  Serial.printf("\nReady! normal = %d, touched is below %d\n", normalValue, threshold);
}

void loop() {
  int value = touchRead(TOUCH_PIN);   // Touching makes this number SMALLER
  bool touched = value < threshold;

  // Switch only at the moment the finger arrives, not while it stays
  if (touched && !wasTouched) {
    lampOn = !lampOn;
    digitalWrite(LED_PIN, lampOn);
    count++;              // One new touch
    Serial.printf("%s, touches = %d\n", lampOn ? "Lamp ON" : "Lamp OFF", count);

    // Every 10th touch: 10, 20, 30...
    if (count % 10 == 0) {
      Serial.println("10 more touches! Flashing LED.");
      for (int i = 0; i < 10; i++) {
        digitalWrite(LED_PIN, HIGH);
        delay(50);
        digitalWrite(LED_PIN, LOW);
        delay(50);
      }
      digitalWrite(LED_PIN, lampOn);  // Put the lamp back as it was
    }
  }
  // Say so when the finger leaves
  if (!touched && wasTouched) {
    Serial.println("Released");
  }
  wasTouched = touched;

  delay(50);
}
