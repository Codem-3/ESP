// Project 9: radar.
// Board: ACEBOTT ESP32-Max with the ESP32 Car Shield V1.0 on top
// Sensor: "Ultrasonic" socket on the shield (Trig = 13, Echo = 14)
// Small SG90 servo only: "Servo" pins, column 25 (brown to GND)

#include <WiFi.h>
#include <WebServer.h>

// No password. The name warns people to stay away (32 characters max)
const char* WIFI_NAME = "NOT WiFi - Radar Is Watching";

const int TRIG_PIN = 13;
const int ECHO_PIN = 14;
const int SERVO_PIN = 25;

WebServer server(80);
int angle = 90;
int step = 2;                          // Degrees per move
int distanceCm = -1;
unsigned long lastMove = 0;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Radar</title>
<style>
body{font-family:monospace;text-align:center;background:#000;color:#3f6;margin:0;padding:16px}
canvas{width:100%;max-width:900px}
</style></head><body>
<h1>RADAR</h1>
<canvas id="c" width="900" height="480"></canvas>
<h2 id="info">Connecting...</h2>
<script>
const g = c.getContext('2d');
const X = 450, Y = 460, R = 430, MAX = 60;   // MAX = range in cm
const dots = {};                             // One reading per angle
function point(deg, radius) {
  const a = deg * Math.PI / 180;
  return [X + Math.cos(a) * radius, Y - Math.sin(a) * radius];
}
function draw(angle) {
  g.fillStyle = '#000'; g.fillRect(0, 0, 900, 480);
  g.strokeStyle = '#163'; g.fillStyle = '#3f6'; g.font = '16px monospace'; g.lineWidth = 1;
  for (let i = 1; i <= 3; i++) {
    g.beginPath(); g.arc(X, Y, R * i / 3, Math.PI, 0); g.stroke();
    g.fillText(MAX * i / 3 + 'cm', X + R * i / 3 - 40, Y + 16);
  }
  g.strokeStyle = '#3f6'; g.lineWidth = 3;
  g.beginPath(); g.moveTo(X, Y); g.lineTo(...point(angle, R)); g.stroke();
  g.fillStyle = '#f33';
  for (const deg in dots) {
    g.beginPath(); g.arc(...point(Number(deg), dots[deg] / MAX * R), 7, 0, 7); g.fill();
  }
}
async function update() {
  try {
    const [angle, cm] = (await (await fetch('/data')).text()).split(',').map(Number);
    if (cm >= 0 && cm <= MAX) dots[angle] = cm; else delete dots[angle];
    info.textContent = `Angle ${angle}  Distance ${cm < 0 ? '--' : cm + ' cm'}`;
    draw(angle);
  } catch (e) { info.textContent = 'No connection to the board'; }
  setTimeout(update, 50);
}
update();
</script></body></html>
)HTML";

// A servo wants a pulse of 500 to 2400 microseconds, 50 times a second
void moveServo(int degrees) {
  long us = map(degrees, 0, 180, 500, 2400);
  ledcWrite(SERVO_PIN, us * 65535 / 20000);
}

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

void showPage() { server.send(200, "text/html; charset=utf-8", PAGE); }
void sendData() { server.send(200, "text/plain", String(angle) + "," + String(distanceCm)); }

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  ledcAttach(SERVO_PIN, 50, 16);
  moveServo(angle);

  WiFi.softAP(WIFI_NAME);
  server.on("/", showPage);
  server.on("/data", sendData);
  server.begin();

  Serial.println("\nReady!");
  Serial.printf("1) Join WiFi: %s (no password)\n", WIFI_NAME);
  Serial.printf("2) Open: http://%s\n", WiFi.softAPIP().toString().c_str());
}

void loop() {
  server.handleClient();

  // Stay centred until someone joins the WiFi (time to fit the horn)
  if (WiFi.softAPgetStationNum() == 0) return;

  if (millis() - lastMove >= 60) {
    distanceCm = readDistance();       // Measure where we are now
    server.handleClient();             // Send it with the matching angle
    angle += step;
    if (angle >= 165 || angle <= 15) step = -step;
    moveServo(angle);                  // Then move to the next spot
    lastMove = millis();
  }
  delay(2);
}
