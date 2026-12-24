// Project 7: fly a plane with your hand.
// Same wiring as parking_sensor: VCC -> 3V3, GND -> GND, Trig -> 26, Echo -> 27

#include <WiFi.h>
#include <WebServer.h>

// No password. The name warns people to stay away (32 characters max)
const char* WIFI_NAME = "NOT WiFi - Pilots Only";

const int TRIG_PIN = 26;
const int ECHO_PIN = 27;
const int LED_PIN = 2;

WebServer server(80);

int distanceCm = -1;                   // -1 means no echo
unsigned long lastMeasure = 0;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hand Plane</title>
<style>
body{font-family:sans-serif;text-align:center;background:#14213d;color:#fff;margin:0;padding:20px}
button{font-size:24px;padding:14px 36px;border:0;border-radius:12px}
h1{margin:10px}
canvas{width:100%;max-width:800px;border-radius:12px}
</style></head><body>
<h1>Hand Plane</h1>
<canvas id="c" width="800" height="450"></canvas>
<p>Hand up = plane up (5 to 40 cm). Dodge the rocks!</p>
<button id="btn">START</button>
<script>
const g = c.getContext('2d');
let target = 225, y = 225, rocks = [], score = 0, best = 0, running = false, frame = 0;
btn.onclick = () => { rocks = []; score = 0; frame = 0; running = true; };
async function update() {
  try {
    const cm = Number(await (await fetch('/distance')).text());
    if (cm >= 0 && cm <= 60)           // Ignore bad readings: keep the last height
      target = 420 - (Math.min(Math.max(cm, 5), 40) - 5) / 35 * 390;
  } catch (e) {}
  setTimeout(update, 70);
}
function draw() {
  y += (target - y) * 0.12;            // Move smoothly
  if (running) {
    frame++;
    if (frame % 90 === 0) rocks.push({x: 830, y: 30 + Math.random() * 390});
    for (const r of rocks) {
      r.x -= 4 + score * 0.2;          // Gets faster as you score
      if (Math.hypot(r.x - 120, r.y - y) < 45) { running = false; best = Math.max(best, score); }
      if (!r.done && r.x < 90) { r.done = true; score++; }
    }
    rocks = rocks.filter(r => r.x > -30);
  }
  g.fillStyle = '#7ec8f2'; g.fillRect(0, 0, 800, 450);
  g.font = '50px sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
  g.save(); g.translate(120, y); g.rotate(Math.PI / 4); g.fillStyle = '#000'; g.fillText('\u2708\uFE0F', 0, 0); g.restore();
  for (const r of rocks) g.fillText('\uD83E\uDEA8', r.x, r.y);
  g.fillStyle = '#14213d'; g.font = '28px sans-serif';
  g.fillText(`Score: ${score}   Best: ${best}`, 400, 25);
  if (!running) { g.font = '48px sans-serif'; g.fillText(frame ? 'CRASH! Press START' : 'Press START', 400, 225); }
  requestAnimationFrame(draw);
}
update();
draw();
</script></body></html>
)HTML";

int readDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  if (duration == 0) return -1;
  return duration / 58;
}

void showPage()     { server.send(200, "text/html; charset=utf-8", PAGE); }
void sendDistance() { server.send(200, "text/plain", String(distanceCm)); }

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);

  WiFi.softAP(WIFI_NAME);
  server.on("/", showPage);
  server.on("/distance", sendDistance);
  server.begin();

  Serial.println("\nReady!");
  Serial.printf("1) Join WiFi: %s (no password)\n", WIFI_NAME);
  Serial.printf("2) Open: http://%s\n", WiFi.softAPIP().toString().c_str());
}

void loop() {
  server.handleClient();

  // Measure about 16 times a second
  if (millis() - lastMeasure >= 60) {
    lastMeasure = millis();
    distanceCm = readDistance();
    digitalWrite(LED_PIN, distanceCm >= 0 && distanceCm <= 45);
  }
  delay(2);
}
