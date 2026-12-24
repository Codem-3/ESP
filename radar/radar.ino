// Project 9: radar.
// Board: ACEBOTT ESP32-Max with the ESP32 Car Shield V1.0 on top
// Sensor: "Ultrasonic" socket on the shield (Trig = 13, Echo = 14)
// Small SG90 servo only: "Servo" pins, column 25 (brown to GND)
// LEDs: "I/O 3V3 GND" pins, columns 12 and 2
// Buzzer: "I/O 5V GND" pins, column 33.  IR receiver: column 4
//
// Remote: OK = start/stop, Left/Right = turn by hand, * = follow mode,
//         Up/Down = alarm distance, # = sound on/off

#include <WiFi.h>
#include <WebServer.h>
#include <IRremote.hpp>

// No password. The name warns people to stay away (32 characters max)
const char* WIFI_NAME = "NOT WiFi - Radar Is Watching";

const int TRIG_PIN = 13;
const int ECHO_PIN = 14;
const int SERVO_PIN = 25;
const int LED_A_PIN = 12;
const int LED_B_PIN = 2;
const int BUZZER_PIN = 33;
const int IR_PIN = 4;

// Button codes of this remote (every press is printed, so you can check)
const int KEY_UP = 0x46, KEY_DOWN = 0x15, KEY_LEFT = 0x44, KEY_RIGHT = 0x43;
const int KEY_OK = 0x40, KEY_STAR = 0x42, KEY_HASH = 0x4A;

WebServer server(80);
int angle = 90;
int step = 2;                          // Degrees per move
int distanceCm = -1;
unsigned long lastMove = 0;
int alarmCm = 30;                      // Closer than this = alarm
bool running = false;                  // Is the radar sweeping?
bool started = false;                  // Has it been started once?
bool soundOn = true;
bool followMode = false;               // Follow an object instead of sweeping
int target = -1;                       // Angle of the followed object (-1 = none)
int hitFrom = -1, hitTo = -1;          // Where it was seen during this pass
int emptyPasses = 0;
unsigned long lastBlink = 0;
bool blinkState = false;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Radar</title>
<style>
*{box-sizing:border-box}
body{font-family:ui-monospace,Menlo,monospace;background:radial-gradient(circle at 50% 30%,#06231a,#010604 75%);
 color:#7dffb2;margin:0;padding:16px;min-height:100vh}
main{max-width:1000px;margin:auto}
header{display:flex;justify-content:space-between;align-items:center;letter-spacing:4px}
#mode{border:1px solid #2a7;border-radius:20px;padding:6px 14px;font-size:14px}
.cards{display:grid;grid-template-columns:repeat(4,1fr);gap:10px}
.card{border:1px solid #164b33;border-radius:10px;background:#03140d;padding:10px}
.card small{color:#4a8a6a}.card b{display:block;font-size:24px;margin-top:4px}
canvas{width:100%;margin:12px 0}
.legend{display:flex;gap:18px;justify-content:center;flex-wrap:wrap;font-size:13px}
.legend i{display:inline-block;width:10px;height:10px;border-radius:50%;margin-right:6px}
body.alert .card,body.alert #mode{border-color:#f43}
</style></head><body><main>
<header><h2>&#9678; SONAR RADAR</h2><span id="mode">CONNECTING</span></header>
<div class="cards">
 <div class="card"><small>ANGLE</small><b id="ang">--</b></div>
 <div class="card"><small>DISTANCE</small><b id="dis">--</b></div>
 <div class="card"><small>ALARM UNDER</small><b id="lim">--</b></div>
 <div class="card"><small>STATUS</small><b id="stat">--</b></div>
</div>
<canvas id="c" width="1000" height="540"></canvas>
<div class="legend">
 <span><i style="background:#ff3b30"></i>Very close (&lt;15 cm)</span>
 <span><i style="background:#ff9500"></i>Close (15-30)</span>
 <span><i style="background:#ffe600"></i>Medium (30-45)</span>
 <span><i style="background:#34e27a"></i>Far (45-60)</span>
</div>
</main>
<script>
const g = c.getContext('2d');
const X = 500, Y = 510, R = 470, MAX = 60, LIFE = 6000;   // MAX = range in cm
let dots = [], trail = [], data = {angle: 90, limit: 30, target: -1}, shown = 90;
const color = cm => cm < 15 ? '#ff3b30' : cm < 30 ? '#ff9500' : cm < 45 ? '#ffe600' : '#34e27a';
function point(deg, radius) {
  const a = deg * Math.PI / 180;
  return [X + Math.cos(a) * radius, Y - Math.sin(a) * radius];
}
function line(deg, radius) {
  g.beginPath(); g.moveTo(X, Y); g.lineTo(...point(deg, radius)); g.stroke();
}
function arc(radius) { g.beginPath(); g.arc(X, Y, radius, Math.PI, 0); g.stroke(); }
function draw() {
  const now = Date.now();
  g.clearRect(0, 0, 1000, 540);
  g.shadowBlur = 0; g.lineWidth = 1; g.font = '14px monospace'; g.textAlign = 'center';
  g.strokeStyle = '#12503a'; g.fillStyle = '#3c9c70';
  for (let cm = 10; cm <= MAX; cm += 10) {
    arc(R * cm / MAX);
    g.fillText(cm, X + R * cm / MAX - 14, Y + 18);
  }
  for (let d = 0; d <= 180; d += 30) {
    line(d, R);
    if (d > 0 && d < 180) g.fillText(d + '\u00b0', ...point(d, R + 16));
  }
  g.setLineDash([8, 8]); g.strokeStyle = '#a33'; arc(R * data.limit / MAX); g.setLineDash([]);

  // Sweep beam with a fading tail
  shown += (data.angle - shown) * 0.25;
  trail.push(shown); if (trail.length > 24) trail.shift();
  g.lineWidth = 4;
  trail.forEach((d, i) => { g.strokeStyle = `rgba(60,255,150,${i / 60})`; line(d, R); });
  g.strokeStyle = '#8fffc0'; g.shadowColor = '#3f9'; g.shadowBlur = 14; line(shown, R);

  // Detected points: colour = distance, older = more faded
  dots = dots.filter(p => now - p.t < LIFE);
  for (const p of dots) {
    g.globalAlpha = 1 - (now - p.t) / LIFE;
    g.fillStyle = g.shadowColor = color(p.cm);
    g.beginPath(); g.arc(...point(p.angle, p.cm / MAX * R), 8, 0, 7); g.fill();
  }
  g.globalAlpha = 1;

  // Lock sight on the followed object
  if (data.target >= 0) {
    const near = dots.filter(p => Math.abs(p.angle - data.target) <= 20);
    if (near.length) {
      const cm = near[near.length - 1].cm;
      const [x, y] = point(data.target, cm / MAX * R), s = 24 + 4 * Math.sin(now / 120);
      g.strokeStyle = g.fillStyle = g.shadowColor = '#fff'; g.lineWidth = 2;
      g.strokeRect(x - s, y - s, 2 * s, 2 * s);
      g.fillText('LOCKED ' + cm + ' cm', x, y - s - 8);
    }
  }
  requestAnimationFrame(draw);
}
async function update() {
  try {
    const [angle, cm, limit, running, follow, target] =
      (await (await fetch('/data')).text()).split(',').map(Number);
    data = {angle, limit, target};
    dots = dots.filter(p => Math.abs(p.angle - angle) > 2);   // Replace old reading
    if (cm > 0 && cm <= MAX) dots.push({angle, cm, t: Date.now()});
    const near = cm > 0 && cm < limit;
    ang.textContent = angle + '\u00b0';
    dis.textContent = cm > 0 ? cm + ' cm' : '--';
    dis.style.color = cm > 0 ? color(cm) : '';
    lim.textContent = limit + ' cm';
    stat.textContent = near ? 'INTRUDER' : 'CLEAR';
    stat.style.color = near ? '#ff3b30' : '';
    document.body.className = near ? 'alert' : '';
    mode.textContent = !running ? 'PAUSED' : !follow ? 'SCANNING' : target < 0 ? 'FOLLOW: SEARCHING' : 'FOLLOW: LOCKED';
  } catch (e) { mode.textContent = 'NO CONNECTION'; }
  setTimeout(update, 60);
}
draw();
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

void showDistanceAlarm() {
  bool near = distanceCm > 0 && distanceCm < alarmCm;
  if (!near) {
    digitalWrite(LED_A_PIN, LOW);
    digitalWrite(LED_B_PIN, LOW);
    ledcWriteTone(BUZZER_PIN, 0);
    blinkState = false;
    return;
  }
  // The closer the object, the faster the blinking and beeping
  unsigned long wait = map(constrain(distanceCm, 5, alarmCm), 5, alarmCm, 60, 300);
  if (millis() - lastBlink < wait) return;
  lastBlink = millis();
  blinkState = !blinkState;
  digitalWrite(LED_A_PIN, blinkState);
  digitalWrite(LED_B_PIN, !blinkState);
  ledcWriteTone(BUZZER_PIN, blinkState && soundOn ? 2000 : 0);
}

// Forget the followed object
void dropTarget() {
  target = hitFrom = hitTo = -1;
  emptyPasses = 0;
}

void moveRadar() {
  bool hit = distanceCm > 0 && distanceCm < alarmCm;
  int dir = step > 0 ? 1 : -1;

  if (followMode && target < 0 && hit) target = angle;       // Found something

  if (followMode && target >= 0) {
    // Scan a small window around the object, then re-centre on it
    if (hit) {
      if (hitFrom < 0 || angle < hitFrom) hitFrom = angle;
      if (angle > hitTo) hitTo = angle;
    }
    int low = max(target - 16, 15), high = min(target + 16, 165);
    angle = constrain(angle + dir * 4, low, high);
    if ((dir > 0 && angle >= high) || (dir < 0 && angle <= low)) {
      step = -step;
      if (hitFrom >= 0) {
        target = (hitFrom + hitTo) / 2;
        emptyPasses = 0;
      } else if (++emptyPasses >= 3) {
        dropTarget();                                        // Lost it, sweep again
      }
      hitFrom = hitTo = -1;
    }
  } else {
    angle = constrain(angle + step, 15, 165);
    if (angle >= 165 || angle <= 15) step = -step;
  }
  moveServo(angle);
}

void readRemote() {
  if (!IrReceiver.decode()) return;
  int key = IrReceiver.decodedIRData.command;
  bool held = IrReceiver.decodedIRData.flags & IRDATA_FLAGS_IS_REPEAT;
  IrReceiver.resume();                 // Ready for the next button
  if (key == 0) return;                // Noise
  if (!held) Serial.printf("Remote button: 0x%02X\n", key);

  if (key == KEY_LEFT || key == KEY_RIGHT) {
    running = false;
    started = true;
    dropTarget();
    angle = constrain(angle + (key == KEY_LEFT ? 6 : -6), 15, 165);
    moveServo(angle);
  }
  if (held) return;                    // The rest act once per press
  if (key == KEY_OK) { running = !running; started = true; }
  if (key == KEY_STAR) {
    followMode = !followMode;
    running = started = true;
    dropTarget();
    Serial.println(followMode ? "Follow mode ON" : "Follow mode OFF");
  }
  if (key == KEY_UP) alarmCm = min(alarmCm + 5, 60);
  if (key == KEY_DOWN) alarmCm = max(alarmCm - 5, 10);
  if (key == KEY_HASH) soundOn = !soundOn;
}

void showPage() { server.send(200, "text/html; charset=utf-8", PAGE); }
void sendData() { server.send(200, "text/plain", String(angle) + "," + String(distanceCm) + "," + alarmCm + "," + running + "," + followMode + "," + target); }

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LED_A_PIN, OUTPUT);
  pinMode(LED_B_PIN, OUTPUT);
  // Servo and buzzer need separate timers, so pick the channels ourselves
  ledcAttachChannel(SERVO_PIN, 50, 16, 0);
  ledcAttachChannel(BUZZER_PIN, 2000, 10, 4);
  moveServo(angle);
  IrReceiver.begin(IR_PIN, DISABLE_LED_FEEDBACK);   // Pin 2 is one of our LEDs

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

  readRemote();

  // Start by itself when the first person joins the WiFi (or press OK)
  if (!started && WiFi.softAPgetStationNum() > 0) {
    started = true;
    running = true;
  }

  if (millis() - lastMove >= 60) {
    distanceCm = readDistance();       // Measure where we are now
    server.handleClient();             // Send it with the matching angle
    if (running) moveRadar();          // Then move to the next spot
    lastMove = millis();
  }
  showDistanceAlarm();
  delay(2);
}
