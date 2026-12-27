// Project 12: the car with the robot arm (ACEBOTT QD007), all in one file.
// Board: ACEBOTT ESP32-Max with the ESP32 Car Shield V1.0
//
// Two seconds after power on the arm moves to its "Park" pose by itself:
// keep your hands away. Press Park before you switch the car off: the weight
// is then above the shoulder, so the arm should not fall down.
// If a motor was not fitted at 90 degrees, fix it with
// the "Trim" buttons (Settings on the page). The board remembers the trim.
//
// Safety: the car stops if it loses the phone. The claw motor sleeps when it
// is not moving, because pushing against something all the time overheats it.
// Only Follow, Avoid and Stack look at the distance sensor. Driving by hand
// and Track do NOT stop for obstacles.
//
// Remote: arrows = drive, 1 / 3 = slide, OK = stop everything,
//         2 = ready, 8 = park, 4 = grab, 6 = drop, 0 = play the recording,
//         5 = track line, 7 = follow, 9 = avoid, * = lights, # = horn

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>

// No password. The name warns people to stay away (32 characters max)
const char* WIFI_NAME = "NOT WiFi - Runaway Car";

// Wheels: a shift register sets the directions, two PWM pins set the speed
const int PWM1_PIN = 19, PWM2_PIN = 23;
const int CLOCK_PIN = 18, ENABLE_PIN = 16, DATA_PIN = 5, LATCH_PIN = 17;
const int TRIG_PIN = 13, ECHO_PIN = 14;
const int LINE_PINS[] = {35, 36, 39};  // Left, middle, right

const int LED_A_PIN = 12, LED_B_PIN = 2;
const int BUZZER_PIN = 21;             // "SDA" on the I2C block: the wrist took its old pin 33

// The remote works on either pin: 34, or 22 (the white "SCL" pin of the I2C block)
const int IR_PINS[] = {34, 22};

// Button codes of the remote
const int KEY_UP = 0x46, KEY_DOWN = 0x15, KEY_LEFT = 0x44, KEY_RIGHT = 0x43;
const int KEY_OK = 0x40, KEY_STAR = 0x42, KEY_HASH = 0x4A;
const int KEY_1 = 0x16, KEY_2 = 0x19, KEY_3 = 0x0D, KEY_4 = 0x0C, KEY_5 = 0x18;
const int KEY_6 = 0x5E, KEY_7 = 0x08, KEY_8 = 0x1C, KEY_9 = 0x5A, KEY_0 = 0x52;

// Direction patterns for the four wheels
const uint8_t STOP = 0, FORWARD = 163, BACKWARD = 92;
const uint8_t SLIDE_LEFT = 106, SLIDE_RIGHT = 149;
const uint8_t TURN_LEFT = 83, TURN_RIGHT = 172;
const uint8_t FRONT_LEFT = 34, FRONT_RIGHT = 129, BACK_LEFT = 72, BACK_RIGHT = 20;

// ---------- Settings you may want to tune ----------
const int BLACK = 2000;                // Line sensor: this or more = black
const int LIFTED = 4000;               // All three this high = car is in the air
const int LINE_SPEED = 180, LINE_TURN = 220;
const int STACK_SPEED = 130, STACK_TURN = 150;
const int STACK_NEAR = 12, STACK_FAR = 14;   // Stop this far from the blocks (cm)
const int DROP_BASE = 160;             // Stack: base angle of the new tower
const int LEVEL_SHOULDER = 13, LEVEL_ELBOW = 11;   // Change for each block higher
const int CLAW_OPEN = 150;
const unsigned long CLAW_AWAKE = 1500; // Claw motor sleeps after this time
const unsigned long CLAW_HOLDING = 8000;   // Longer while carrying something
const unsigned long LOST_PHONE = 3000; // Modes stop after this time without a phone

struct Joint {
  const char* name;
  int pin;
  int minAngle, maxAngle;              // Limits of the slider
  int rest;                            // Angle in the "Park" pose: straight up, balanced
  float speed;                         // Degrees per second
  int trim;                            // Fixes the fitting; a trim saved from the page wins
  bool on;
  float target, now;                   // Angle before the trim / sent to the motor
};
Joint joints[] = {
  {"Base",     25,  0, 180, 90, 60, 0, false, 90, 90},
  {"Shoulder", 26, 60, 180, 83, 35, -60, false, 90, 90},   // Below 60 the motor is at its end
  {"Elbow",    27,  0, 180, 170, 60, 10, false, 90, 90},
  {"Wrist",    33,  0, 180, 90, 60, -15, false, 90, 90},
  {"Claw",      4, 90, 180, 90, 90, -60, false, 90, 90},   // 90 = closed, 180 = open
};
const int JOINTS = 5, BASE = 0, SHOULDER = 1, ELBOW = 2, WRIST = 3, CLAW = 4;
const int MAX_TRIM = 104;
const int MOTOR_MIN = -14;             // A bit below 0: 400 us, the lowest ACEBOTT uses
const int START_DELAY = 2000;          // Time to move your hands away after power on
const int US_AT_0 = 544, US_AT_180 = 2400;   // Pulse width in microseconds

// Where a block on the floor is. "Set pick pose" on the page changes it.
struct Pick { int shoulder, elbow, wrist, claw; };
Pick pick = {153, 115, 90, 95};

// ---------- Recordings: 6 lists of 20 poses, kept after power off ----------
const int RECORDS = 6, MAX_POSES = 20;
uint8_t poses[RECORDS][MAX_POSES][JOINTS];
uint8_t poseCount[RECORDS];
int record = 0;                        // The selected one

// ---------- Arm movements waiting for their turn ----------
const int KEEP = -1;                   // Leave this joint where it is
struct Step { int angle[JOINTS]; int pause; };
Step steps[64];
int stepCount = 0, stepIndex = 0;
bool stepping = false;                 // A step was given and is not finished
unsigned long arrivedAt = 0;

enum Mode { MANUAL, TRACK, FOLLOW, AVOID, STACK };
Mode mode = MANUAL;
int stage = 0, tries = 0, blocks = 3;
bool needPhone = true;                 // false = the mode was started by the remote
unsigned long waitUntil = 0, lineSeen = 0, lastSeen = 0;
uint8_t nextMove = STOP;               // Avoid: second half of the escape
int lineValue[3];

WebServer server(80);
WiFiServer appServer(100);             // The ACEBOTT phone app talks here
WiFiClient app;
bool appDriving = false;
unsigned long appHeard = 0;
Preferences memory;
uint8_t moving = STOP;
int speedValue = 180;                  // 0 to 255
int distanceCm = -1;
unsigned long stopAt = 0, lastMeasure = 0, lastArmStep = 0, clawMoved = 0;
int turningOn = JOINTS;                // Next joint to turn on (JOINTS = none)
unsigned long turnOnAt = 0;
const char* warning = "";              // Shown on the page
bool lightsOn = false;
unsigned long hornUntil = 0;
int buzzerNow = 0;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>Arm car</title>
<style>
*{box-sizing:border-box;user-select:none;-webkit-user-select:none}
body{font-family:ui-monospace,Menlo,monospace;background:#0b0f1a;color:#dfe6ff;text-align:center;margin:0 auto;padding:12px;max-width:460px}
.pad{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;margin:10px 0}
.six{grid-template-columns:repeat(6,1fr)}
button{font:inherit;font-size:15px;color:inherit;background:#1b2440;border:1px solid #3a4a80;border-radius:12px;height:54px;touch-action:none}
button.on{background:#3d6bff}
.red{background:#8a1f2b}
h3{margin:16px 0 6px}
#info{position:sticky;top:0;background:#0b0f1a;padding:8px;margin:0;z-index:1}
input{width:100%;height:32px}
.box{background:#121a30;border-radius:12px;padding:10px;margin:8px 0;text-align:left}
.row{display:flex;gap:6px;align-items:center;justify-content:space-between}
.row button{height:44px;flex:1}
.bad{color:#ff8a7a}
.simple .setup{display:none}
</style></head><body class="simple">
<h3 id="info">Connecting...</h3>
<div class="pad">
 <button data-d="frontleft">&#8598;</button><button data-d="forward">&#9650;</button><button data-d="frontright">&#8599;</button>
 <button data-d="left">&#9664;</button><button class="red" data-d="stop">STOP</button><button data-d="right">&#9654;</button>
 <button data-d="backleft">&#8601;</button><button data-d="backward">&#9660;</button><button data-d="backright">&#8600;</button>
 <button data-d="turnleft">&#8634; Turn</button><span style="align-self:center">Speed <span id="val">180</span></span><button data-d="turnright">Turn &#8635;</button>
</div>
<input id="speed" type="range" min="120" max="255" value="180">
<div class="row"><button data-a="lights" id="lights">Lights</button><button data-a="horn">Horn</button></div>

<h3>BY ITSELF</h3>
<div class="pad">
 <button data-m="1">Track line</button><button data-m="2">Follow me</button><button data-m="3">Avoid</button>
 <button data-m="4">Stack</button><button id="blocks">3 blocks</button><span id="line" style="align-self:center;font-size:12px"></span>
</div>

<h3>ARM</h3>
<div class="pad">
 <button data-a="grab">Grab</button><button data-a="drop">Drop</button><button id="power" class="red">Arm OFF</button>
 <button data-a="ready">Ready</button><button data-a="park">Park</button><span></span>
 <button data-a="setpick" class="setup">Set pick pose</button><button data-a="setpark" class="setup">Set park pose</button>
</div>
<div id="list"></div>

<h3>RECORD</h3>
<div class="pad six" id="records"></div>
<div class="pad">
 <button data-a="save">Save pose</button><button data-a="play" id="play">Play</button><button data-a="clear">Clear</button>
</div>

<h3>GO TO POINT (cm)</h3>
<div class="box">
 <div>X left / right: <b id="xv"></b></div><input id="x" type="range" min="-19" max="19" value="0">
 <div>Y forward: <b id="yv"></b></div><input id="y" type="range" min="0" max="19" value="14">
 <div>Z height: <b id="zv"></b></div><input id="z" type="range" min="0" max="28" value="12">
 <button id="go" style="width:100%">Go</button>
</div>
<button id="settings" style="width:100%">Settings</button>
<p id="ir" class="setup"></p>
<script>
const $ = id => document.getElementById(id), all = q => document.querySelectorAll(q);
const send = url => fetch(url).then(r => r.text()).catch(() => 'No connection');
let current = null, timer = null, notice = '', noticeUntil = 0;
function drive(dir) {                      // Repeat while the button is held
  if (dir === current) return;
  release();
  current = dir;
  const go = () => send(`/drive?d=${dir}&s=${$('speed').value}`);
  go(); timer = setInterval(go, 150);
}
function release() {
  clearInterval(timer);
  if (current && current !== 'stop') send('/drive?d=stop');
  current = null;
}
for (const b of all('[data-d]')) {
  b.onpointerdown = () => { b.classList.add('on'); drive(b.dataset.d); };
  b.onpointerup = b.onpointerleave = b.onpointercancel = () => {
    if (b.classList.contains('on')) { b.classList.remove('on'); release(); }
  };
}
onblur = release;
$('speed').oninput = () => $('val').textContent = $('speed').value;

async function tell(url) {                 // Send and show any warning
  const answer = await send(url);
  if (answer !== 'ok') { notice = answer; noticeUntil = Date.now() + 3000; }
}
let armOn = false, modeNow = 0, blocks = 3;
for (const b of all('[data-a]')) b.onclick = () => tell('/arm?a=' + b.dataset.a);
for (const b of all('[data-m]')) b.onclick = () => tell(`/mode?m=${modeNow == b.dataset.m ? 0 : b.dataset.m}&blocks=${blocks}`);
$('blocks').onclick = () => { blocks = blocks % 3 + 1; $('blocks').textContent = blocks + (blocks > 1 ? ' blocks' : ' block'); };
$('power').onclick = () => tell('/arm?a=' + (armOn ? 'off' : 'on'));
$('settings').onclick = () => $('settings').classList.toggle('on', !document.body.classList.toggle('simple'));
for (let i = 0; i < 6; i++) {
  const b = document.createElement('button');
  b.onclick = () => tell('/arm?a=select&n=' + i);
  $('records').append(b);
}
for (const k of ['x', 'y', 'z']) ($(k).oninput = () => $(k + 'v').textContent = $(k).value)();
$('go').onclick = () => tell(`/point?x=${$('x').value}&y=${$('y').value}&z=${$('z').value}`);

const rows = [];
function build(list) {
  list.forEach((j, i) => {
    const box = document.createElement('div');
    box.className = 'box';
    box.innerHTML = `<div class="row"><b>${j.name} <span class="angle"></span></b><button class="power setup" style="flex:0 0 80px"></button></div>
      <input type="range" min="${j.min}" max="${j.max}">
      <div class="row setup"><button data-t="-5">-5</button><button data-t="-1">-1</button>
      <span class="trim"></span><button data-t="1">+1</button><button data-t="5">+5</button></div>`;
    $('list').append(box);
    const q = s => box.querySelector(s);
    const row = {slider: q('input'), angle: q('.angle'), power: q('.power'), trim: q('.trim'), wanted: null, busy: false, touched: 0};
    const push = async () => {             // One request at a time, newest value wins
      if (row.busy) return;
      row.busy = true;
      while (row.wanted !== null) {
        const v = row.wanted; row.wanted = null;
        await tell(`/joint?j=${i}&angle=${v}`);
      }
      row.busy = false;
    };
    row.slider.oninput = () => {
      row.touched = Date.now(); row.wanted = row.slider.value;
      row.angle.textContent = row.slider.value + '\u00b0';
      push();
    };
    row.power.onclick = () => tell(`/joint?j=${i}&on=${row.power.classList.contains('on') ? 0 : 1}`);
    for (const b of box.querySelectorAll('[data-t]')) b.onclick = () => tell(`/joint?j=${i}&trim=${b.dataset.t}`);
    rows.push(row);
  });
}
async function refresh() {
  try {
    const s = await (await fetch('/status')).json();
    if (!rows.length) build(s.joints);
    s.joints.forEach((j, i) => {
      const r = rows[i];
      if (Date.now() - r.touched > 700) { r.slider.value = j.angle; r.angle.textContent = j.angle + '\u00b0'; }
      r.power.textContent = j.on ? 'ON' : 'off';
      r.power.classList.toggle('on', j.on);
      const end = j.angle + j.trim < -14 || j.angle + j.trim > 180;
      r.trim.textContent = `Trim ${j.trim > 0 ? '+' : ''}${j.trim}${end ? ' END' : ''}`;
      r.trim.classList.toggle('bad', end);
    });
    armOn = s.joints.some(j => j.on);
    $('power').textContent = armOn ? 'Arm OFF' : 'Arm on';
    $('power').classList.toggle('red', armOn);
    $('lights').classList.toggle('on', s.lights);
    modeNow = s.mode;
    for (const b of all('[data-m]')) b.classList.toggle('on', b.dataset.m == s.mode);
    [...$('records').children].forEach((b, i) => {
      b.textContent = s.counts[i] ? `${i + 1}:${s.counts[i]}` : i + 1;
      b.classList.toggle('on', i === s.record);
    });
    $('play').textContent = `Play (${s.counts[s.record]})`;
    $('play').classList.toggle('on', s.busy);
    $('line').textContent = 'Line ' + s.line.join(' ');
    $('ir').textContent = `Remote: pin 34 = ${s.ir[0]} pulses, pin 22 = ${s.ir[1]}, last key ${s.ir[2] < 0 ? 'none' : '0x' + s.ir[2].toString(16)}`;
    const name = ['', 'TRACKING', 'FOLLOWING', 'AVOIDING', 'STACKING'][s.mode];
    $('info').textContent = Date.now() < noticeUntil ? notice : s.warning ? s.warning
      : (name || 'Connected') + (s.cm < 0 ? '' : ` - ${s.cm} cm`);
  } catch (e) { $('info').textContent = 'No connection'; }
  setTimeout(refresh, 300);
}
refresh();
</script></body></html>
)HTML";

// ---------- Wheels ----------
void drive(uint8_t direction, int speed) {
  moving = direction;
  int power = direction == STOP ? 0 : speed * 4;   // 10-bit PWM
  ledcWrite(PWM1_PIN, power);
  ledcWrite(PWM2_PIN, power);
  digitalWrite(LATCH_PIN, LOW);
  shiftOut(DATA_PIN, CLOCK_PIN, MSBFIRST, direction);
  digitalWrite(LATCH_PIN, HIGH);
}

void driveFor(uint8_t direction, int speed, int ms) {
  stopAt = millis() + ms;
  drive(direction, speed);
}

int readDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 15000);
  if (duration == 0) return -1;
  return duration / 58;
}

// One place decides what the buzzer and the lights do right now
void updateSoundAndLights() {
  unsigned long now = millis();
  bool armWaiting = turningOn == 0 && (long)(turnOnAt - now) > 0;   // "Hands away!" beeps
  int tone = 0;
  if ((long)(hornUntil - now) > 0) tone = 1500;
  else if (armWaiting && now / 200 % 2) tone = 2000;
  else if (moving == BACKWARD && now / 300 % 2) tone = 1000;
  if (tone != buzzerNow) {
    ledcWriteTone(BUZZER_PIN, tone);
    buzzerNow = tone;
  }

  bool blinking = armWaiting || mode != MANUAL;   // Moving by itself
  bool a = blinking ? now / 250 % 2 : lightsOn;
  digitalWrite(LED_A_PIN, a);
  digitalWrite(LED_B_PIN, blinking ? !a : lightsOn);
}

// ---------- Arm ----------
// The angle the motor itself must reach
float motorAngle(const Joint& j) { return constrain(j.target + j.trim, (float)MOTOR_MIN, 180.0f); }

void writeServo(const Joint& j) {
  float us = US_AT_0 + j.now * (US_AT_180 - US_AT_0) / 180;
  ledcWrite(j.pin, us * 65535 / 20000);
}

// The first move is a jump: a servo cannot tell us where it is.
// The claw stays asleep until it is really asked to move.
void turnOn(Joint& j) {
  if (j.on) return;
  j.on = true;
  j.now = motorAngle(j);
  if (&j != &joints[CLAW]) writeServo(j);
}

void turnOff(Joint& j) {
  j.on = false;
  ledcWrite(j.pin, 0);                 // No pulses: the motor goes loose
}

// Would the claw hit the floor? (sizes in cm, from the ACEBOTT library)
bool hitsFloor(float shoulder, float elbow) {
  return 7.5 * sin(radians(shoulder)) + 17.5 * sin(radians(shoulder + 180 - elbow)) + 13 <= 0;
}

bool armBusy() { return stepping || stepIndex < stepCount; }

void clearSteps() { stepCount = stepIndex = 0; stepping = false; }

void addStep(int joint, int angle, int pause = 300) {
  if (stepCount >= 64) return;
  Step& s = steps[stepCount++];
  for (int& a : s.angle) a = KEEP;
  s.angle[joint] = constrain(angle, joints[joint].minAngle, joints[joint].maxAngle);
  s.pause = pause;
}

// Lift: shoulder and elbow together, to where the arm is lightest
void addLift(int pause) {
  addStep(SHOULDER, joints[SHOULDER].rest, pause);
  steps[stepCount - 1].angle[ELBOW] = joints[ELBOW].rest;
}

// Go down to a block, close or open the claw, and come up again
void addVisit(int level, int claw) {
  addStep(WRIST, pick.wrist, 0);
  addStep(ELBOW, pick.elbow - level * LEVEL_ELBOW);
  addStep(SHOULDER, pick.shoulder - level * LEVEL_SHOULDER, 500);
  addStep(CLAW, claw, 500);
  addLift(400);
}

// Move every motor a little towards its target
void updateArm() {
  unsigned long now = millis();
  if (turningOn < JOINTS && (long)(now - turnOnAt) >= 0) {   // One by one: less current
    turnOn(joints[turningOn]);
    turnOnAt = now + (turningOn == SHOULDER ? 1000 : 500);   // The shoulder lifts the most
    turningOn++;
  }
  if (now - lastArmStep < 20) return;
  float seconds = min(now - lastArmStep, 60UL) / 1000.0;
  lastArmStep = now;

  bool arrived = true;
  for (Joint& j : joints) {
    if (!j.on) continue;
    float gap = motorAngle(j) - j.now;
    if (gap == 0) continue;
    arrived = false;
    float step = j.speed * seconds;
    j.now = fabs(gap) <= step ? motorAngle(j) : j.now + (gap > 0 ? step : -step);
    writeServo(j);
    if (&j == &joints[CLAW]) clawMoved = now;
  }
  // Let the claw motor rest: its gears keep holding light things
  if (now - clawMoved > (armBusy() ? CLAW_HOLDING : CLAW_AWAKE)) ledcWrite(joints[CLAW].pin, 0);

  if (!armBusy()) return;
  if (!arrived) { arrivedAt = now; return; }
  if (stepping) {
    if (now - arrivedAt < (unsigned long)steps[stepIndex].pause) return;
    stepping = false;
    stepIndex++;
  }
  if (stepIndex >= stepCount) { clearSteps(); return; }
  for (int i = 0; i < JOINTS; i++)
    if (steps[stepIndex].angle[i] != KEEP) joints[i].target = steps[stepIndex].angle[i];
  stepping = true;
  arrivedAt = now;
}

// Why the arm cannot start a job now ("" = it can)
const char* armProblem() {
  if (turningOn < JOINTS) return "Arm is starting, wait";
  for (const Joint& j : joints) if (!j.on) return "Turn the arm on first";
  return "";
}

// Move the claw to a point. x = right, y = forward, z = up, from the middle
// of the base (cm). The arm is two sticks (7 and 12 cm) on a base 8 cm high.
const char* goToPoint(float x, float y, float z) {
  const float UPPER = 7, FORE = 12;
  float reach = sqrt(x * x + y * y) - 1;
  float up = z - 2 - 8;
  float d = sqrt(reach * reach + up * up);
  if (y < 0 || reach < 0 || d > UPPER + FORE - 0.1 || d < FORE - UPPER + 0.1) return "Out of reach";

  float base = 90 - degrees(atan2(x, y));
  float lift = atan2(up, reach) + acos((d * d + UPPER * UPPER - FORE * FORE) / (2 * UPPER * d));
  float shoulder = 180 - degrees(lift);
  float elbow = degrees(acos((UPPER * UPPER + FORE * FORE - d * d) / (2 * UPPER * FORE)));
  if (shoulder < joints[SHOULDER].minAngle || shoulder > joints[SHOULDER].maxAngle) return "Out of reach";
  if (hitsFloor(shoulder, elbow)) return "Too low: it would hit the floor";

  clearSteps();
  addStep(BASE, lround(base), 100);
  bool elbowFirst = !hitsFloor(joints[SHOULDER].target, elbow);
  if (elbowFirst) addStep(ELBOW, lround(elbow), 100);
  addStep(SHOULDER, lround(shoulder), 100);
  if (!elbowFirst) addStep(ELBOW, lround(elbow), 100);
  return "ok";
}

// ---------- Things the car does by itself ----------
void setMode(Mode next) {
  appDriving = false;
  needPhone = true;
  if (next == mode) return;
  if (mode == STACK) clearSteps();
  drive(STOP, 0);
  mode = next;
  stage = tries = 0;
  nextMove = STOP;
  waitUntil = lineSeen = lastSeen = millis();
  distanceCm = -1;
  if (next != MANUAL) warning = "";
}

void readLine() { for (int i = 0; i < 3; i++) lineValue[i] = analogRead(LINE_PINS[i]); }

void followLine(int speed, int turnSpeed) {
  bool left = lineValue[0] >= BLACK, middle = lineValue[1] >= BLACK, right = lineValue[2] >= BLACK;
  bool lifted = lineValue[0] >= LIFTED && lineValue[1] >= LIFTED && lineValue[2] >= LIFTED;
  if (lifted) { drive(STOP, 0); return; }
  if (left || middle || right) lineSeen = millis();
  if (middle) driveFor(FORWARD, speed, 200);
  else if (left && !right) driveFor(TURN_LEFT, turnSpeed, 200);
  else if (right && !left) driveFor(TURN_RIGHT, turnSpeed, 200);
  else if (millis() - lineSeen < 1500) stopAt = millis() + 200;   // Lost it: keep going a bit
  else drive(STOP, 0);
}

void runFollow() {
  int cm = distanceCm;
  if (cm < 0 || cm > 50 || (cm >= 15 && cm <= 20)) drive(STOP, 0);
  else if (cm < 15) driveFor(BACKWARD, 200, 200);
  else driveFor(FORWARD, cm <= 25 ? 180 : 220, 200);
}

void runAvoid() {
  if ((long)(millis() - waitUntil) < 0) return;
  if (nextMove != STOP) {              // Second half of the escape
    driveFor(nextMove, 180, 500);
    waitUntil = millis() + 550;
    nextMove = STOP;
  } else if (distanceCm > 0 && distanceCm <= 25) {
    int way = random(4);
    if (way < 2) driveFor(way ? TURN_LEFT : TURN_RIGHT, 180, 1000);
    else {
      driveFor(BACKWARD, 180, 500);
      nextMove = way == 2 ? SLIDE_LEFT : SLIDE_RIGHT;
    }
    waitUntil = stopAt + 50;
  } else driveFor(FORWARD, 180, 200);
}

// Follow the line to a tower of blocks, then rebuild it at the side
void runStack() {
  bool near = distanceCm > 0 && distanceCm <= STACK_FAR;
  if (stage == 0) {                    // On the way (checked twice: one echo can be wrong)
    tries = near ? tries + 1 : 0;
    if (tries < 2) return;
    drive(STOP, 0);
    stage = 1;
    tries = 0;
    waitUntil = millis() + 500;
  } else if (stage == 1) {             // Small steps to the right distance
    if ((long)(millis() - waitUntil) < 0) return;
    if (distanceCm >= STACK_NEAR && distanceCm <= STACK_FAR) {
      clearSteps();
      addLift(300);
      addStep(BASE, 90);
      for (int i = 0; i < blocks; i++) {
        addStep(CLAW, CLAW_OPEN);
        addVisit(blocks - 1 - i, pick.claw);   // Take the top block
        addStep(BASE, DROP_BASE);
        addVisit(i, CLAW_OPEN);                // Put it on the new tower
        addStep(BASE, 90);
      }
      stage = 2;
    } else if (++tries > 15) {
      setMode(MANUAL);
      warning = "Stack: could not stop at the right distance";
    } else {
      driveFor(distanceCm > 0 && distanceCm < STACK_NEAR ? BACKWARD : FORWARD, STACK_SPEED, 70);
      waitUntil = millis() + 500;
    }
  } else if (!armBusy()) setMode(TRACK);       // Done: go on along the line
}

// ---------- IR receiver ----------
// Every button sends pulses (NEC code). The time between two pulses tells what
// it is: 13.5 ms = start, 11.25 ms = still held, 2.25 ms = 1, 1.125 ms = 0
struct IrInput { unsigned long last; uint32_t data; int bits; };
IrInput irInputs[2];
volatile unsigned long irPulses[2];
volatile int irKey = -1;               // A new key, waiting to be read
volatile bool irHeld = false;
volatile int lastKey = -1;
volatile unsigned long lastKeyTime = 0;

void IRAM_ATTR onIrPulse(void* arg) {
  int n = (int)(intptr_t)arg;
  IrInput& in = irInputs[n];
  unsigned long now = micros(), gap = now - in.last;
  in.last = now;
  irPulses[n] = irPulses[n] + 1;

  if (gap > 12500 && gap < 14500) { in.bits = 0; in.data = 0; return; }
  if (gap > 10500 && gap < 12000) {    // Same button is still held
    if (lastKey >= 0 && now - lastKeyTime < 250000) { irKey = lastKey; irHeld = true; lastKeyTime = now; }
    in.bits = 32;
    return;
  }
  if (gap < 800 || gap > 2700) { in.bits = 32; return; }   // Noise: wait for a new start
  if (in.bits >= 32) return;
  if (gap > 1700) in.data |= 1UL << in.bits;
  if (++in.bits < 32) return;
  uint8_t key = in.data >> 16, check = in.data >> 24;
  if ((uint8_t)~key != check) return;  // The key is sent twice, the second time inverted
  irKey = key;
  lastKey = key;
  irHeld = false;
  lastKeyTime = now;
}

// ---------- Web page ----------
void answer(const char* text) { server.send(200, "text/plain", text); }

void handleDrive() {
  String d = server.arg("d");
  if (server.hasArg("s")) speedValue = constrain((int)server.arg("s").toInt(), 0, 255);
  uint8_t direction = d == "forward" ? FORWARD : d == "backward" ? BACKWARD
                    : d == "left" ? SLIDE_LEFT : d == "right" ? SLIDE_RIGHT
                    : d == "turnleft" ? TURN_LEFT : d == "turnright" ? TURN_RIGHT
                    : d == "frontleft" ? FRONT_LEFT : d == "frontright" ? FRONT_RIGHT
                    : d == "backleft" ? BACK_LEFT : d == "backright" ? BACK_RIGHT : STOP;
  setMode(MANUAL);                     // Driving by hand ends the other modes
  driveFor(direction, speedValue, 500);   // The page must keep repeating the command
  answer("ok");
}

void handleMode() {
  int m = server.arg("m").toInt();
  if (m < MANUAL || m > STACK) return answer("No such mode");
  if (m == STACK && *armProblem()) return answer(armProblem());
  if (server.hasArg("blocks")) blocks = constrain((int)server.arg("blocks").toInt(), 1, 3);
  if (m != MANUAL) clearSteps();
  setMode((Mode)m);
  answer("ok");
}

const char* moveJoint(int i, int angle) {
  Joint& j = joints[i];
  angle = constrain(angle, j.minAngle, j.maxAngle);
  float shoulder = i == SHOULDER ? angle : joints[SHOULDER].target;
  float elbow = i == ELBOW ? angle : joints[ELBOW].target;
  if ((i == SHOULDER || i == ELBOW) && hitsFloor(shoulder, elbow)) return "Too low: it would hit the floor";
  if (turningOn >= JOINTS) turnOn(j);  // Moving a slider wakes the motor
  j.target = angle;
  return "ok";
}

// Moving the arm by hand stops whatever it was doing
void stopJobs() {
  if (mode == STACK) setMode(MANUAL);
  clearSteps();
}

void handleJoint() {
  int i = server.hasArg("j") ? server.arg("j").toInt() : -1;
  if (i < 0 || i >= JOINTS) return answer("No such joint");
  Joint& j = joints[i];
  stopJobs();

  if (server.hasArg("on")) {
    turningOn = JOINTS;
    if (server.arg("on") == "1") turnOn(j); else turnOff(j);
  }
  if (server.hasArg("trim")) {
    j.trim = constrain(j.trim + (int)server.arg("trim").toInt(), -MAX_TRIM, MAX_TRIM);
    memory.putInt(j.name, j.trim);
    Serial.printf("%s trim: %d\n", j.name, j.trim);
  }
  answer(server.hasArg("angle") ? moveJoint(i, server.arg("angle").toInt()) : "ok");
}

void storeRecords() {
  memory.putBytes("poses", poses, sizeof(poses));
  memory.putBytes("counts", poseCount, sizeof(poseCount));
}

const char* armAction(const String& a) {
  if (a == "lights") { lightsOn = !lightsOn; return "ok"; }
  if (a == "horn") { hornUntil = millis() + 300; return "ok"; }
  if (a == "select") {
    record = constrain((int)server.arg("n").toInt(), 0, RECORDS - 1);
    return "ok";
  }
  if (a == "save") {
    if (poseCount[record] >= MAX_POSES) return "Memory full: 20 poses";
    for (int i = 0; i < JOINTS; i++) poses[record][poseCount[record]][i] = joints[i].target;
    poseCount[record]++;
    storeRecords();
    return "ok";
  }
  if (a == "setpick") {
    pick = {(int)joints[SHOULDER].target, (int)joints[ELBOW].target, (int)joints[WRIST].target, (int)joints[CLAW].target};
    memory.putBytes("pick", &pick, sizeof(pick));
    return "Pick pose saved";
  }

  if (a == "setpark") {
    int park[CLAW];
    for (int i = 0; i < CLAW; i++) park[i] = joints[i].rest = joints[i].target;
    memory.putBytes("park2", park, sizeof(park));
    return "Park pose saved";
  }

  stopJobs();
  if (a == "clear") { poseCount[record] = 0; storeRecords(); return "ok"; }
  if (a == "on") { warning = ""; turningOn = 0; turnOnAt = millis(); return "ok"; }
  if (a == "off") {
    turningOn = JOINTS;
    for (Joint& j : joints) turnOff(j);
    return "ok";
  }
  // Ready and Park leave the claw alone, so it does not drop or squeeze
  if (a == "ready") { for (int i = 0; i < CLAW; i++) joints[i].target = 90; return "ok"; }
  if (a == "park") { for (int i = 0; i < CLAW; i++) joints[i].target = joints[i].rest; return "ok"; }

  if (*armProblem()) return armProblem();
  if (a == "grab") {
    addLift(100);
    addStep(CLAW, CLAW_OPEN);
    addVisit(0, pick.claw);
  } else if (a == "drop") {
    addLift(100);
    addVisit(0, CLAW_OPEN);
  } else if (a == "play") {
    if (poseCount[record] == 0) return "Save a pose first";
    for (int p = 0; p < poseCount[record]; p++) {
      Step& s = steps[stepCount++];
      for (int i = 0; i < JOINTS; i++) s.angle[i] = poses[record][p][i];
      s.pause = 400;
    }
  }
  return "ok";
}

const char* startPoint(float x, float y, float z) {
  if (*armProblem()) return armProblem();
  stopJobs();
  return goToPoint(x, y, z);
}

void handleStatus() {
  lastSeen = millis();
  String s = "{\"cm\":" + String(distanceCm) + ",\"mode\":" + String((int)mode) + ",\"record\":" + String(record)
           + ",\"busy\":" + (armBusy() ? "true" : "false") + ",\"lights\":" + (lightsOn ? "true" : "false")
           + ",\"warning\":\"" + warning + "\",\"counts\":[";
  for (int i = 0; i < RECORDS; i++) s += String(i ? "," : "") + String((int)poseCount[i]);
  s += "],\"line\":[";
  for (int i = 0; i < 3; i++) s += String(i ? "," : "") + String(lineValue[i]);
  s += "],\"ir\":[" + String((int)irPulses[0]) + "," + String((int)irPulses[1]) + "," + String((int)lastKey);
  s += "],\"joints\":[";
  for (int i = 0; i < JOINTS; i++) {
    const Joint& j = joints[i];
    char part[120];
    snprintf(part, sizeof(part), "%s{\"name\":\"%s\",\"min\":%d,\"max\":%d,\"angle\":%d,\"trim\":%d,\"on\":%s}",
             i ? "," : "", j.name, j.minAngle, j.maxAngle, (int)j.target, j.trim, j.on ? "true" : "false");
    s += part;
  }
  server.send(200, "application/json", s + "]}");
}

// ---------- The ACEBOTT phone app ----------
// The app moves the arm with /control?var=car&val=<command>&s1=...&s5=...
void handleControl() {
  lastSeen = millis();
  int val = server.arg("val").toInt();
  const char* reply = "";
  const int JOINT_OF[] = {BASE, SHOULDER, ELBOW, CLAW, BASE, SHOULDER, ELBOW, CLAW, WRIST, WRIST};   // 21 to 30
  const char* ANGLE_OF[] = {"s1", "s2", "s3", "s4", "s1", "s2", "s3", "s4", "s5", "s5"};
  if (val >= 21 && val <= 30) {
    const char* name = ANGLE_OF[val - 21];
    if (server.hasArg(name)) { stopJobs(); moveJoint(JOINT_OF[val - 21], server.arg(name).toInt()); }
  }
  else if (val == 31) { armAction("save"); reply = "1"; }
  else if (val == 34) armAction("play");
  else if (val == 35) { armAction("clear"); reply = "1"; }
  else if (val >= 41 && val <= 46) { record = val - 41; reply = poseCount[record] ? "1" : "0"; }
  else if (val == 54) startPoint(server.arg("s1").toInt(), server.arg("s2").toInt(), server.arg("s3").toInt());
  else if (val == 70) armAction("park");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "text/html", reply);
}

// The app drives with packets: FF 55 length ..., action at 9, device at 10, value at 12
void appPacket(int action, int device, int value) {
  const uint8_t WAYS[] = {STOP, FORWARD, BACKWARD, SLIDE_LEFT, SLIDE_RIGHT, FRONT_LEFT, BACK_LEFT,
                          FRONT_RIGHT, BACK_RIGHT, TURN_LEFT, TURN_RIGHT};
  if (action == 1 && device == 0x0D) speedValue = value;
  else if (action == 1 && device == 0x05) lightsOn = value;
  else if (action == 1 && device == 0x03) hornUntil = millis() + 300;
  else if (action == 1 && device == 0x0C && value <= 10) {
    setMode(MANUAL);
    driveFor(WAYS[value], speedValue, 500);
    appDriving = value != 0;
  }
  else if (action == 3) setMode(MANUAL);
  else if (action == 4 || action == 5) setMode(TRACK);
  else if (action == 6) setMode(AVOID);
  else if (action == 7) setMode(FOLLOW);
}

void readApp() {
  static uint8_t packet[64];
  static int index = 0, left = 0;      // index 0 = waiting for the start
  static uint8_t previous = 0;
  if (!app || !app.connected()) {
    if (appDriving) { appDriving = false; drive(STOP, 0); }
    app = appServer.accept();
    index = previous = 0;
    if (!app) return;
    appHeard = millis();
  }
  while (app.available()) {
    uint8_t c = app.read();
    appHeard = lastSeen = millis();
    if (index == 0) {
      if (previous == 0xFF && c == 0x55) index = 2;
      previous = c;
      continue;
    }
    if (index == 2) left = c; else left--;
    if (index < 64) packet[index] = c;
    index++;
    if (left <= 0) {
      if (index > 12 && index <= 64) appPacket(packet[9], packet[10], packet[12]);
      else if (index > 10 && index <= 64) appPacket(packet[9], packet[10], 0);
      index = previous = 0;
    }
  }
  // The app sends one packet per press, so keep driving while it is connected
  if (appDriving && millis() - appHeard < 5000) stopAt = millis() + 500;
}

// ---------- IR remote ----------
void remoteDrive(uint8_t direction) {
  setMode(MANUAL);
  driveFor(direction, speedValue, 250);
}

// Press again to end the mode
void remoteMode(Mode m) {
  clearSteps();
  setMode(mode == m ? MANUAL : m);
  needPhone = false;
}

void stopEverything() {
  setMode(MANUAL);
  drive(STOP, 0);
  clearSteps();
  for (Joint& j : joints) if (j.on) j.target = j.now - j.trim;   // Freeze the arm here
}

void readRemote() {
  if (irKey < 0) return;
  int key = irKey;
  bool held = irHeld;
  irKey = -1;
  if (!held) Serial.printf("Remote key: 0x%02X\n", key);

  if (key == KEY_UP) remoteDrive(FORWARD);
  if (key == KEY_DOWN) remoteDrive(BACKWARD);
  if (key == KEY_LEFT) remoteDrive(TURN_LEFT);
  if (key == KEY_RIGHT) remoteDrive(TURN_RIGHT);
  if (key == KEY_1) remoteDrive(SLIDE_LEFT);
  if (key == KEY_3) remoteDrive(SLIDE_RIGHT);
  if (key == KEY_OK) stopEverything();
  if (held) return;                    // The rest act once per press
  if (key == KEY_2) armAction("ready");
  if (key == KEY_8) armAction("park");
  if (key == KEY_4) armAction("grab");
  if (key == KEY_6) armAction("drop");
  if (key == KEY_0) armAction("play");
  if (key == KEY_5) remoteMode(TRACK);
  if (key == KEY_7) remoteMode(FOLLOW);
  if (key == KEY_9) remoteMode(AVOID);
  if (key == KEY_STAR) armAction("lights");
  if (key == KEY_HASH) armAction("horn");
}

void setup() {
  Serial.begin(115200);
  for (int pin : {CLOCK_PIN, ENABLE_PIN, DATA_PIN, LATCH_PIN, TRIG_PIN, LED_A_PIN, LED_B_PIN}) pinMode(pin, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  for (int pin : LINE_PINS) pinMode(pin, INPUT);

  // Wheels and arm need different pulse speeds, so pick the channels:
  // 0 and 1 share one timer, 2 to 6 use others, and 8 has its own for the buzzer
  ledcAttachChannel(PWM1_PIN, 500, 10, 0);
  ledcAttachChannel(PWM2_PIN, 500, 10, 1);
  ledcAttachChannel(BUZZER_PIN, 2000, 10, 8);
  ledcWrite(BUZZER_PIN, 0);
  digitalWrite(ENABLE_PIN, LOW);
  drive(STOP, 0);

  memory.begin("arm");
  if (!memory.getBool("shoulderFix")) {   // Once: forget the old wrong shoulder trim
    memory.remove("Shoulder");
    memory.putBool("shoulderFix", true);
  }
  for (int i = 0; i < JOINTS; i++) {
    joints[i].trim = constrain((int)memory.getInt(joints[i].name, joints[i].trim), -MAX_TRIM, MAX_TRIM);
    ledcAttachChannel(joints[i].pin, 50, 16, 2 + i);
    ledcWrite(joints[i].pin, 0);
  }
  int park[CLAW];                      // "park2": the first version leaned forward
  if (memory.getBytesLength("park2") == sizeof(park)) {
    memory.getBytes("park2", park, sizeof(park));
    for (int i = 0; i < CLAW; i++) joints[i].rest = constrain(park[i], joints[i].minAngle, joints[i].maxAngle);
  }
  for (int i = 0; i < CLAW; i++) joints[i].target = joints[i].rest;   // Start in the Park pose
  if (memory.getBytesLength("pick") == sizeof(pick)) memory.getBytes("pick", &pick, sizeof(pick));
  if (memory.getBytesLength("poses") == sizeof(poses) && memory.getBytesLength("counts") == sizeof(poseCount)) {
    memory.getBytes("poses", poses, sizeof(poses));
    memory.getBytes("counts", poseCount, sizeof(poseCount));
  }

  // A weak battery resets the board when the motors start. Without this check
  // the arm would jerk and reset again and again.
  if (esp_reset_reason() == ESP_RST_BROWNOUT) warning = "Battery is weak: arm is off";
  else { turningOn = 0; turnOnAt = millis() + START_DELAY; }

  WiFi.softAP(WIFI_NAME);
  server.on("/", []() { server.send(200, "text/html; charset=utf-8", PAGE); });
  server.on("/drive", handleDrive);
  server.on("/mode", handleMode);
  server.on("/joint", handleJoint);
  server.on("/arm", []() { answer(armAction(server.arg("a"))); });
  server.on("/point", []() {
    answer(startPoint(server.arg("x").toInt(), server.arg("y").toInt(), server.arg("z").toInt()));
  });
  server.on("/status", handleStatus);
  server.on("/control", handleControl);
  server.begin();
  appServer.begin();
  for (int i = 0; i < 2; i++) {
    irInputs[i].bits = 32;
    pinMode(IR_PINS[i], IR_PINS[i] < 34 ? INPUT_PULLUP : INPUT);
    attachInterruptArg(IR_PINS[i], onIrPulse, (void*)(intptr_t)i, FALLING);
  }

  Serial.println("\nReady!");
  Serial.printf("1) Join WiFi: %s (no password)\n", WIFI_NAME);
  Serial.printf("2) Open: http://%s\n", WiFi.softAPIP().toString().c_str());
}

void loop() {
  server.handleClient();
  readApp();
  readRemote();
  updateArm();
  readLine();

  bool measured = millis() - lastMeasure >= (mode == MANUAL ? 250 : 60);
  if (measured) {
    distanceCm = readDistance();
    lastMeasure = millis();
  }
  if (mode != MANUAL && needPhone && millis() - lastSeen > LOST_PHONE) {
    setMode(MANUAL);
    warning = "Stopped: the phone was away";
  }
  if (mode == TRACK) followLine(LINE_SPEED, LINE_TURN);
  if (mode == STACK && stage == 0) followLine(STACK_SPEED, STACK_TURN);
  if (measured && mode == FOLLOW) runFollow();
  if (measured && mode == AVOID) runAvoid();
  if (measured && mode == STACK) runStack();

  if (moving != STOP && (long)(millis() - stopAt) >= 0) drive(STOP, 0);
  updateSoundAndLights();
  delay(2);
}
