// Project 3: reaction game.
// Touch pin 4 to start. Wait for the blue LED, then touch as fast as you can.
// Do not touch the board while it starts.

const int TOUCH_PIN = 4;
const int LED_PIN = 2;

int threshold = 0;            // A reading below this means "touched"
unsigned long best = 0;       // Best time so far (0 = no score yet)

bool isTouched() {
  return touchRead(TOUCH_PIN) < threshold;
}

// Wait until the finger leaves the pin
void waitForRelease() {
  while (isTouched()) delay(10);
  delay(100);
}

void blinkLed(int times) {
  for (int i = 0; i < times; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(80);
    digitalWrite(LED_PIN, LOW);
    delay(80);
  }
}

void playRound() {
  Serial.println("\nGet ready... wait for the light.");
  unsigned long wait = random(2000, 6000);   // 2 to 6 seconds
  unsigned long start = millis();
  while (millis() - start < wait) {
    if (isTouched()) {
      Serial.println("Too early! Cheater :)");
      blinkLed(5);
      return;                                // End this round
    }
    delay(5);
  }

  digitalWrite(LED_PIN, HIGH);
  unsigned long lightOn = millis();
  while (!isTouched()) {
    if (millis() - lightOn > 3000) {
      digitalWrite(LED_PIN, LOW);
      Serial.println("Too slow! Are you asleep?");
      return;
    }
    delay(1);
  }
  unsigned long time = millis() - lightOn;
  digitalWrite(LED_PIN, LOW);

  Serial.printf("Your time: %lu ms\n", time);
  if(time <200){
    Serial.println("Very fast!");
  }
  else if(time <500){
    Serial.println("Not bad! just average.");
  }
  else if(time <1000){
    Serial.println("Omg! are you even awake?");
  }
  else{
    Serial.println("You dead or what?");
  }
  if (best == 0 || time < best) {
    best = time;
    Serial.println("New record!");
    blinkLed(3);
  }
  Serial.printf("Best: %lu ms\n", best);
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(LED_PIN, OUTPUT);

  long total = 0;
  for (int i = 0; i < 50; i++) {
    total += touchRead(TOUCH_PIN);
    delay(10);
  }
  threshold = (total / 50) * 85 / 100;

  Serial.println("\nReady! Touch to start.");
}

void loop() {
  if (isTouched()) {
    waitForRelease();
    playRound();
    waitForRelease();
    Serial.println("Touch to play again.");
  }
  delay(10);
}
