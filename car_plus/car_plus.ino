// Project 11: the car with more features (web page + IR remote).
// Board: ACEBOTT ESP32-Max with the ESP32 Car Shield V1.0 (kit QD001)
//
// Safety: in manual driving the car stops if it hears nothing for a moment,
// and it will not drive forward into something closer than 15 cm.
// The sensor cannot see edges: use it on the floor, not on a table.
//
// Remote: arrows = drive, 1 / 3 = slide, OK = stop everything,
//         2 = dance, 4 = roam by itself, 5 = guard, 6 = mood, 8 = radar,
//         * = lights, 0 = salam, 7 = hi, 9 = I love you, # = rude

#include <WiFi.h>
#include <WebServer.h>
#include <IRremote.hpp>
#include "voice.h"

// No password. The name warns people to stay away (32 characters max)
const char* WIFI_NAME = "NOT WiFi - Runaway Car";

// Motors: a shift register sets the directions, two PWM pins set the speed
const int PWM1_PIN = 19, PWM2_PIN = 23;
const int CLOCK_PIN = 18, ENABLE_PIN = 16, DATA_PIN = 5, LATCH_PIN = 17;

const int TRIG_PIN = 13, ECHO_PIN = 14, SERVO_PIN = 25;
const int LED_A_PIN = 12, LED_B_PIN = 2, BUZZER_PIN = 33, IR_PIN = 4;

// Direction patterns for the four wheels
const uint8_t STOP = 0, FORWARD = 163, BACKWARD = 92;
const uint8_t SLIDE_LEFT = 106, SLIDE_RIGHT = 149;
const uint8_t TURN_LEFT = 83, TURN_RIGHT = 172;

// Button codes of the remote
const int KEY_UP = 0x46, KEY_DOWN = 0x15, KEY_LEFT = 0x44, KEY_RIGHT = 0x43;
const int KEY_OK = 0x40, KEY_STAR = 0x42, KEY_HASH = 0x4A;
const int KEY_1 = 0x16, KEY_2 = 0x19, KEY_3 = 0x0D, KEY_4 = 0x0C;
const int KEY_5 = 0x18, KEY_6 = 0x5E, KEY_8 = 0x1C;
const int KEY_7 = 0x08, KEY_9 = 0x5A, KEY_0 = 0x52;

const int GUARD_CM = 40;               // Guard reacts to things closer than this
// Roaming: tune these four if the car still bumps or turns badly
const int FRONT_CM = 35;               // Something ahead closer than this: stop
const int SIDE_CM = 22;                // Something at the side: steer away
const int ROAM_SPEED = 150;            // Slow enough to react in time
const int TURN_SPEED = 200;            // Turning needs more power
const int TURN_MS_PER_DEGREE = 10;     // Raise it if the car turns too little
const unsigned long BORED_AFTER = 30000;

// A show is a list of steps: move, sound and head position
struct Step { uint8_t move; int ms; int tone; int head; };

const Step DANCE[] = {
  {SLIDE_LEFT, 400, 523, 150}, {SLIDE_RIGHT, 400, 659, 30},
  {SLIDE_LEFT, 400, 523, 150}, {SLIDE_RIGHT, 400, 659, 30},
  {FORWARD, 300, 784, 90},     {BACKWARD, 300, 659, 90},
  {TURN_LEFT, 800, 880, 150},  {TURN_RIGHT, 800, 988, 30},
  {STOP, 150, 0, 90},          {STOP, 200, 1047, 60},
  {STOP, 200, 784, 120},       {STOP, 400, 1047, 90}
};
const Step BORED[] = {
  {STOP, 500, 0, 140}, {STOP, 500, 0, 40}, {STOP, 300, 440, 90},
  {STOP, 500, 330, 90}, {TURN_LEFT, 200, 0, 90}, {TURN_RIGHT, 200, 0, 90}
};
const Step STARTLED[] = {
  {BACKWARD, 300, 1800, 90}, {STOP, 150, 0, 60}, {STOP, 150, 1800, 120}, {STOP, 200, 0, 90}
};

enum Mode { MANUAL, GUARD, ROAM, SHOW };

WebServer server(80);
Mode mode = MANUAL;
uint8_t moving = STOP;
int speedValue = 180;                  // 0 to 255
int distanceCm = -1;
unsigned long stopAt = 0;              // Stop when this time comes
unsigned long lastMeasure = 0;
unsigned long hornUntil = 0;
unsigned long flashUntil = 0;          // Lights blink until this time
unsigned long waitUntil = 0;           // Modes: let the servo or car finish
unsigned long lastActivity = 0;
bool lightsOn = false;
bool moodOn = false;
bool radarOn = true;
int lookAngle = 90, lookStep = 6;      // Where the sensor is looking
int previousCm = -1;
int roamStage = 0, leftCm = 0, rightCm = 0;
const Step* show = nullptr;
int showLength = 0, showIndex = 0, showTone = 0;
int buzzerNow = 0;
int powerNow = 0;                      // Speed for self driving (0 = use slider)
const int ANGLES[] = {30, 50, 70, 90, 110, 130, 150};   // Right to left
int around[7];                         // Last distance seen at each angle
int scanIndex = 3, scanDir = 1, turns = 0;
uint8_t turnWay = TURN_LEFT;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>Car</title>
<style>
*{box-sizing:border-box;user-select:none;-webkit-user-select:none}
body{font-family:ui-monospace,Menlo,monospace;background:#0b0f1a;color:#dfe6ff;text-align:center;margin:0;padding:12px}
.pad{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;max-width:420px;margin:10px auto}
button{font:inherit;font-size:16px;color:inherit;background:#1b2440;border:1px solid #3a4a80;border-radius:12px;
 height:64px;touch-action:none}
button.on{background:#3d6bff}
#stop{background:#8a1f2b}
input,canvas{width:100%;max-width:420px}
canvas{background:#021008;border-radius:12px}
</style></head><body>
<h3 id="info">Connecting...</h3>
<canvas id="c" width="420" height="230"></canvas>
<div class="pad">
 <button data-d="turnleft">&#8634; Turn</button><button data-d="forward">&#9650;</button><button data-d="turnright">Turn &#8635;</button>
 <button data-d="left">&#9664; Slide</button><button id="stop" data-d="stop">STOP</button><button data-d="right">Slide &#9654;</button>
 <button data-a="hi">Hi</button><button data-d="backward">&#9660;</button><button data-a="lights">Lights</button>
</div>
<div class="pad">
 <button data-a="dance" id="dance">Dance</button><button data-a="roam" id="roam">Roam</button><button data-a="guard" id="guard">Guard</button>
 <button data-a="mood" id="mood">Mood</button><button data-a="radar" id="radar">Radar</button>
</div>
<div class="pad">
 <button data-a="salam">Salam</button><button data-a="love">I love you</button><button data-a="rude">F*** you</button>
</div>
<p>Speed <span id="val">180</span></p>
<input id="speed" type="range" min="120" max="255" value="180">
<p>Keyboard: arrows = drive and turn, A / D = slide, Space = say hi</p>
<script>
let current = null, timer = null, dots = [], head = 90;
const send = url => fetch(url).catch(() => info.textContent = 'No connection');
function drive(dir) {                      // Repeat while the button is held
  if (dir === current) return;
  release();
  current = dir;
  const go = () => send(`/drive?d=${dir}&s=${speed.value}`);
  go(); timer = setInterval(go, 150);
}
function release() {
  clearInterval(timer);
  if (current && current !== 'stop') send('/drive?d=stop');
  current = null;
}
for (const b of document.querySelectorAll('[data-d]')) {
  b.onpointerdown = () => { b.classList.add('on'); drive(b.dataset.d); };
  b.onpointerup = b.onpointerleave = b.onpointercancel = () => {
    if (b.classList.contains('on')) { b.classList.remove('on'); release(); }
  };
}
for (const b of document.querySelectorAll('[data-a]')) b.onclick = () => send('/do?a=' + b.dataset.a);
speed.oninput = () => val.textContent = speed.value;
const keys = {ArrowUp: 'forward', ArrowDown: 'backward', ArrowLeft: 'turnleft', ArrowRight: 'turnright', KeyA: 'left', KeyD: 'right'};
onkeydown = e => {
  if (keys[e.code]) { e.preventDefault(); drive(keys[e.code]); }
  if (e.code === 'Space') { e.preventDefault(); send('/do?a=hi'); }
};
onkeyup = e => { if (keys[e.code] === current) release(); };
onblur = release;

const g = c.getContext('2d'), X = 210, Y = 215, R = 195, MAX = 80;   // cm
function point(deg, r) {
  const a = deg * Math.PI / 180;
  return [X + Math.cos(a) * r, Y - Math.sin(a) * r];
}
function draw() {
  g.clearRect(0, 0, 420, 230);
  g.strokeStyle = '#164b33'; g.lineWidth = 1; g.fillStyle = '#3c9c70'; g.font = '11px monospace';
  for (let cm = 20; cm <= MAX; cm += 20) {
    g.beginPath(); g.arc(X, Y, R * cm / MAX, Math.PI, 0); g.stroke();
    g.fillText(cm, X + R * cm / MAX - 14, Y + 11);
  }
  g.strokeStyle = '#8fffc0'; g.lineWidth = 2;
  g.beginPath(); g.moveTo(X, Y); g.lineTo(...point(head, R)); g.stroke();
  dots = dots.filter(p => Date.now() - p.t < 4000);
  for (const p of dots) {
    g.fillStyle = p.cm < 15 ? '#ff3b30' : p.cm < 30 ? '#ff9500' : p.cm < 50 ? '#ffe600' : '#34e27a';
    g.beginPath(); g.arc(...point(p.angle, p.cm / MAX * R), 6, 0, 7); g.fill();
  }
}
async function status() {
  try {
    const [cm, angle, m, moodOn, radarOn] = (await (await fetch('/status')).text()).split(',').map(Number);
    head = angle;
    dots = dots.filter(p => Math.abs(p.angle - angle) > 4);
    if (cm > 0 && cm <= MAX) dots.push({angle, cm, t: Date.now()});
    const name = ['MANUAL', 'GUARD', 'ROAMING', 'SHOW TIME'][m];
    info.textContent = `${name} - ${cm < 0 ? '--' : cm + ' cm'}`;
    guard.classList.toggle('on', m === 1);
    roam.classList.toggle('on', m === 2);
    dance.classList.toggle('on', m === 3);
    mood.classList.toggle('on', !!moodOn);
    radar.classList.toggle('on', !!radarOn);
    draw();
  } catch (e) { info.textContent = 'No connection'; }
  setTimeout(status, 120);
}
status();
</script></body></html>
)HTML";

void drive(uint8_t direction) {
  if (direction == STOP && moving != STOP && mode == MANUAL) flashUntil = millis() + 600;
  moving = direction;
  int power = direction == STOP ? 0 : (powerNow ? powerNow : speedValue) * 4;   // 10-bit PWM
  ledcWrite(PWM1_PIN, power);
  ledcWrite(PWM2_PIN, power);
  digitalWrite(LATCH_PIN, LOW);
  shiftOut(DATA_PIN, CLOCK_PIN, MSBFIRST, direction);
  digitalWrite(LATCH_PIN, HIGH);
}

// Drive for a number of milliseconds
void driveFor(uint8_t direction, int ms) {
  stopAt = millis() + ms;
  drive(direction);
}

void look(int degrees) {
  lookAngle = degrees;
  long us = map(degrees, 0, 180, 500, 2400);
  ledcWrite(SERVO_PIN, us * 65535 / 20000);
}

int readDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 20000);
  if (duration == 0) return -1;
  return duration / 58;
}

// Move the sensor one step left or right
void sweep() {
  if (lookAngle + lookStep > 150 || lookAngle + lookStep < 30) lookStep = -lookStep;
  look(lookAngle + lookStep);
}

bool blocked() { return lookAngle == 90 && distanceCm > 0 && distanceCm < 15; }

void setMode(Mode next) {
  if (mode == next && next != SHOW) return;
  mode = next;
  drive(STOP);
  look(90);
  showTone = 0;
  roamStage = 0;
  powerNow = 0;
  scanIndex = 3;
  turns = 0;
  for (int& d : around) d = 400;
  distanceCm = -1;
  waitUntil = lastActivity = millis();
  waitUntil += 500;
  Serial.printf("Mode: %d\n", mode);
}

void startShow(const Step* steps, int length) {
  setMode(SHOW);
  show = steps;
  showLength = length;
  showIndex = 0;
  waitUntil = millis();
}

void runShow() {
  if ((long)(millis() - waitUntil) < 0) return;
  if (showIndex >= showLength) { setMode(MANUAL); return; }
  Step s = show[showIndex++];
  showTone = s.tone;
  look(s.head);
  driveFor(s.move, s.ms);
  waitUntil = millis() + s.ms;
  flashUntil = waitUntil;
}

void runGuard() {
  if (moving != STOP || (long)(millis() - waitUntil) < 0) return;
  distanceCm = readDistance();

  if (distanceCm > 0 && distanceCm < GUARD_CM) {
    int offset = lookAngle - 90;       // Positive = on the left
    if (abs(offset) > 15) {            // Turn the car to face it
      look(90);
      driveFor(offset > 0 ? TURN_LEFT : TURN_RIGHT, abs(offset) * TURN_MS_PER_DEGREE);
      waitUntil = stopAt + 300;
    } else {                           // Facing it: shout
      hornUntil = millis() + 200;
      flashUntil = millis() + 500;
      waitUntil = millis() + 600;
    }
    return;
  }
  lookStep = lookStep > 0 ? 8 : -8;
  sweep();
  waitUntil = millis() + 90;
}

// One clean distance: the middle of three readings, 400 = nothing there
int steadyDistance() {
  int r[3];
  for (int i = 0; i < 3; i++) {
    r[i] = readDistance();
    if (r[i] <= 0) r[i] = 400;
    delay(8);
  }
  return max(min(r[0], r[1]), min(max(r[0], r[1]), r[2]));
}

// Is something too close in front (the three middle angles)?
bool frontBlocked() { return around[2] < FRONT_CM || around[3] < FRONT_CM || around[4] < FRONT_CM; }

void turnFor(uint8_t way, int ms) {
  powerNow = TURN_SPEED;
  driveFor(way, ms);
  waitUntil = stopAt + 150;
}

// Roaming: keep scanning while driving. When blocked, stop, look all around,
// turn towards the most open side, and only drive again if the front is clear.
void runRoam() {
  if ((long)(millis() - waitUntil) < 0) return;

  if (roamStage == 0) {                // Driving and scanning
    distanceCm = readDistance();
    around[scanIndex] = distanceCm <= 0 ? 400 : distanceCm;
    if (frontBlocked()) {
      drive(STOP);
      hornUntil = millis() + 120;
      roamStage = 1;
      scanIndex = 0;
      look(ANGLES[0]);
      waitUntil = millis() + 300;
      return;
    }
    // Something at one side: nudge away from it
    bool nearRight = around[0] < SIDE_CM || around[1] < SIDE_CM;
    bool nearLeft = around[5] < SIDE_CM || around[6] < SIDE_CM;
    if (nearRight != nearLeft) {
      turnFor(nearRight ? TURN_LEFT : TURN_RIGHT, 120);
      for (int& d : around) d = 400;   // Old readings are wrong after turning
    } else {
      powerNow = ROAM_SPEED;
      driveFor(FORWARD, 250);
      waitUntil = millis() + 70;       // Time for the head to move
    }
    if (scanIndex + scanDir > 6 || scanIndex + scanDir < 0) scanDir = -scanDir;
    scanIndex += scanDir;
    look(ANGLES[scanIndex]);

  } else if (roamStage == 1) {         // Stopped: careful look all around
    around[scanIndex] = steadyDistance();
    distanceCm = around[scanIndex];
    if (++scanIndex < 7) {
      look(ANGLES[scanIndex]);
      waitUntil = millis() + 130;
      return;
    }
    // Score each direction by its narrowest neighbour, so gaps are wide enough
    int best = 0, bestScore = -1;
    for (int i = 0; i < 7; i++) {
      int score = min(around[i], min(around[max(i - 1, 0)], around[min(i + 1, 6)]));
      if (score > bestScore) { best = i; bestScore = score; }
    }
    look(90);
    turnWay = ANGLES[best] >= 90 ? TURN_LEFT : TURN_RIGHT;
    if (bestScore < FRONT_CM) {        // Boxed in: back out, then turn far
      powerNow = TURN_SPEED;
      driveFor(BACKWARD, 450);
      waitUntil = stopAt + 150;
      roamStage = 2;
    } else {
      turnFor(turnWay, max(abs(ANGLES[best] - 90), 45) * TURN_MS_PER_DEGREE);
      roamStage = 3;
    }

  } else if (roamStage == 2) {         // Backed out, now turn far
    turnFor(turnWay, 135 * TURN_MS_PER_DEGREE);
    roamStage = 3;

  } else {                             // Check the front before moving again
    for (int i = 2; i <= 4; i++) {
      look(ANGLES[i]);
      delay(150);
      around[i] = steadyDistance();
    }
    look(90);
    distanceCm = around[3];
    if (frontBlocked() && turns < 8) { // Not enough: keep turning the same way
      turns++;
      turnFor(turnWay, 45 * TURN_MS_PER_DEGREE);
    } else {
      roamStage = turns < 8 ? 0 : 1;   // Stuck all round: look again
      turns = 0;
      scanIndex = roamStage == 0 ? 3 : 0;
      look(ANGLES[scanIndex]);
      waitUntil = millis() + 300;
    }
  }
}

// Manual driving: brake, radar and moods
void runManual() {
  unsigned long now = millis();
  if (now - lastMeasure >= 80) {
    lastMeasure = now;
    distanceCm = readDistance();
    if (moving == FORWARD && blocked()) drive(STOP);

    // Startled: something suddenly appears very close while standing still
    bool sudden = lookAngle == 90 && distanceCm > 0 && distanceCm < 10 && previousCm > 25;
    previousCm = lookAngle == 90 ? distanceCm : -1;
    if (moodOn && moving == STOP && sudden) {
      startShow(STARTLED, sizeof(STARTLED) / sizeof(Step));
      return;
    }

    // Radar sweeps, but always looks ahead while driving forward.
    // With mood on and the car standing still, it keeps looking ahead.
    if (moving == FORWARD || !radarOn || (moodOn && moving == STOP)) {
      if (lookAngle != 90) look(90);
    } else {
      lookStep = lookStep > 0 ? 10 : -10;
      sweep();
    }
  }
  if (moodOn && now - lastActivity > BORED_AFTER) startShow(BORED, sizeof(BORED) / sizeof(Step));
}

// A driving command; the sender must keep repeating it
void command(uint8_t direction, int ms) {
  setMode(MANUAL);                     // Driving by hand ends the other modes
  lastActivity = millis();
  if (direction == FORWARD) {
    if (lookAngle != 90) {             // Look ahead before moving
      look(90);
      distanceCm = -1;
    }
    if (blocked()) direction = STOP;
  }
  driveFor(direction, ms);
}

// Play recorded speech: very fast pulses whose width follows the sound wave,
// while the head moves and the lights blink.
// Everything else waits for about a second, so the motors stop first.
void say(const uint8_t* voice, int length) {
  setMode(MANUAL);
  drive(STOP);
  ledcChangeFrequency(BUZZER_PIN, 62500, 8);
  unsigned long next = micros();
  for (int i = 0; i < length; i++) {
    ledcWrite(BUZZER_PIN, voice[i]);
    if (i % 2000 == 0) {               // Every quarter of a second
      bool side = i / 2000 % 2;
      look(side ? 110 : 70);
      digitalWrite(LED_A_PIN, side);
      digitalWrite(LED_B_PIN, !side);
    }
    while ((long)(micros() - next) < 0) {}
    next += 125;                       // 8000 samples a second
  }
  ledcWrite(BUZZER_PIN, 0);
  ledcChangeFrequency(BUZZER_PIN, 2000, 10);
  buzzerNow = 0;
  look(90);
  distanceCm = previousCm = -1;
}

// Actions shared by the web page and the remote
void action(const String& name) {
  lastActivity = millis();
  if (name == "salam") say(SALAM, sizeof(SALAM));
  else if (name == "hi") say(HI, sizeof(HI));
  else if (name == "love") say(LOVE, sizeof(LOVE));
  else if (name == "rude") say(RUDE, sizeof(RUDE));
  else if (name == "lights") lightsOn = !lightsOn;
  else if (name == "radar") radarOn = !radarOn;
  else if (name == "mood") moodOn = !moodOn;
  else if (name == "guard") setMode(mode == GUARD ? MANUAL : GUARD);
  else if (name == "roam") setMode(mode == ROAM ? MANUAL : ROAM);
  else if (name == "dance") {
    if (mode == SHOW) setMode(MANUAL);
    else startShow(DANCE, sizeof(DANCE) / sizeof(Step));
  }
}

// One place decides what the buzzer and the lights do right now
void updateSoundAndLights() {
  unsigned long now = millis();
  int tone = 0;
  if ((long)(hornUntil - now) > 0) tone = 1500;
  else if (mode == SHOW) tone = showTone;
  else if (moving == BACKWARD && now / 300 % 2 == 0) tone = 1000;
  if (tone != buzzerNow) {
    ledcWriteTone(BUZZER_PIN, tone);
    buzzerNow = tone;
  }

  bool flashing = (long)(flashUntil - now) > 0;
  bool a = flashing ? now / 100 % 2 : lightsOn;
  bool b = flashing ? !a : lightsOn;
  digitalWrite(LED_A_PIN, a);
  digitalWrite(LED_B_PIN, b);
}

void handleDrive() {
  String d = server.arg("d");
  if (server.hasArg("s")) speedValue = constrain(server.arg("s").toInt(), 0, 255);
  uint8_t direction = d == "forward" ? FORWARD : d == "backward" ? BACKWARD
                    : d == "left" ? SLIDE_LEFT : d == "right" ? SLIDE_RIGHT
                    : d == "turnleft" ? TURN_LEFT : d == "turnright" ? TURN_RIGHT : STOP;
  command(direction, 500);
  server.send(200, "text/plain", "ok");
}

void readRemote() {
  if (!IrReceiver.decode()) return;
  int key = IrReceiver.decodedIRData.command;
  bool held = IrReceiver.decodedIRData.flags & IRDATA_FLAGS_IS_REPEAT;
  IrReceiver.resume();

  if (key == KEY_UP) command(FORWARD, 250);
  if (key == KEY_DOWN) command(BACKWARD, 250);
  if (key == KEY_LEFT) command(TURN_LEFT, 250);
  if (key == KEY_RIGHT) command(TURN_RIGHT, 250);
  if (key == KEY_1) command(SLIDE_LEFT, 250);
  if (key == KEY_3) command(SLIDE_RIGHT, 250);
  if (key == KEY_OK) command(STOP, 0);
  if (held) return;                    // The rest act once per press
  if (key == KEY_2) action("dance");
  if (key == KEY_4) action("roam");
  if (key == KEY_5) action("guard");
  if (key == KEY_6) action("mood");
  if (key == KEY_8) action("radar");
  if (key == KEY_STAR) action("lights");
  if (key == KEY_0) action("salam");
  if (key == KEY_7) action("hi");
  if (key == KEY_9) action("love");
  if (key == KEY_HASH) action("rude");
}

void setup() {
  Serial.begin(115200);
  for (int pin : {CLOCK_PIN, ENABLE_PIN, DATA_PIN, LATCH_PIN, TRIG_PIN, LED_A_PIN, LED_B_PIN}) pinMode(pin, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  // Different speeds of pulses need separate timers, so pick the channels
  ledcAttachChannel(PWM1_PIN, 500, 10, 0);
  ledcAttachChannel(PWM2_PIN, 500, 10, 1);
  ledcAttachChannel(SERVO_PIN, 50, 16, 2);
  ledcAttachChannel(BUZZER_PIN, 2000, 10, 4);

  digitalWrite(ENABLE_PIN, LOW);
  drive(STOP);
  look(90);                            // Sensor looks straight ahead
  IrReceiver.begin(IR_PIN, DISABLE_LED_FEEDBACK);

  WiFi.softAP(WIFI_NAME);
  server.on("/", []() { server.send(200, "text/html; charset=utf-8", PAGE); });
  server.on("/drive", handleDrive);
  server.on("/do", []() { action(server.arg("a")); server.send(200, "text/plain", "ok"); });
  server.on("/status", []() {
    server.send(200, "text/plain", String(distanceCm) + "," + lookAngle + "," + mode + "," + moodOn + "," + radarOn);
  });
  server.begin();

  Serial.println("\nReady!");
  Serial.printf("1) Join WiFi: %s (no password)\n", WIFI_NAME);
  Serial.printf("2) Open: http://%s\n", WiFi.softAPIP().toString().c_str());
}

void loop() {
  server.handleClient();
  readRemote();

  if (mode == GUARD) runGuard();
  else if (mode == ROAM) runRoam();
  else if (mode == SHOW) runShow();
  else runManual();

  if (moving != STOP && (long)(millis() - stopAt) >= 0) drive(STOP);
  updateSoundAndLights();
  delay(2);
}
