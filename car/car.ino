// Project 10: drive the car from a phone, a computer or the IR remote.
// Board: ACEBOTT ESP32-Max with the ESP32 Car Shield V1.0 (kit QD001)
//
// Safety: the car stops if it hears nothing for a moment,
// and it will not drive forward into something closer than 15 cm.

#include <WiFi.h>
#include <WebServer.h>
#include <IRremote.hpp>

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

WebServer server(80);
uint8_t moving = STOP;
int speedValue = 180;                  // 0 to 255
int distanceCm = -1;
unsigned long stopAt = 0;              // Stop when this time comes
unsigned long lastMeasure = 0;
unsigned long hornUntil = 0;
bool lightsOn = false;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>Car</title>
<style>
*{box-sizing:border-box;user-select:none;-webkit-user-select:none}
body{font-family:ui-monospace,Menlo,monospace;background:#0b0f1a;color:#dfe6ff;text-align:center;margin:0;padding:16px}
.pad{display:grid;grid-template-columns:repeat(3,1fr);gap:10px;max-width:420px;margin:12px auto}
button{font:inherit;font-size:18px;color:inherit;background:#1b2440;border:1px solid #3a4a80;border-radius:14px;
 height:84px;touch-action:none}
button.on{background:#3d6bff}
#stop{background:#8a1f2b}
input{width:100%;max-width:420px}
</style></head><body>
<h2>CAR CONTROL</h2>
<h3 id="info">Connecting...</h3>
<div class="pad">
 <button data-d="turnleft">&#8634; Turn</button><button data-d="forward">&#9650;</button><button data-d="turnright">Turn &#8635;</button>
 <button data-d="left">&#9664; Slide</button><button id="stop" data-d="stop">STOP</button><button data-d="right">Slide &#9654;</button>
 <button id="horn">Horn</button><button data-d="backward">&#9660;</button><button id="lights">Lights</button>
</div>
<p>Speed <span id="val">180</span></p>
<input id="speed" type="range" min="120" max="255" value="180">
<p>Keyboard: arrows = drive and turn, A / D = slide, Space = horn</p>
<script>
let current = null, timer = null;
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
  if (current) send('/drive?d=stop');
  current = null;
}
for (const b of document.querySelectorAll('[data-d]')) {
  b.onpointerdown = () => { b.classList.add('on'); drive(b.dataset.d); };
  b.onpointerup = b.onpointerleave = b.onpointercancel = () => {
    if (b.classList.contains('on')) { b.classList.remove('on'); release(); }
  };
}
horn.onclick = () => send('/horn');
lights.onclick = () => send('/lights');
speed.oninput = () => val.textContent = speed.value;
const keys = {ArrowUp: 'forward', ArrowDown: 'backward', ArrowLeft: 'turnleft', ArrowRight: 'turnright', KeyA: 'left', KeyD: 'right'};
onkeydown = e => {
  if (keys[e.code]) { e.preventDefault(); drive(keys[e.code]); }
  if (e.code === 'Space') { e.preventDefault(); send('/horn'); }
};
onkeyup = e => { if (keys[e.code] === current) release(); };
onblur = release;
async function status() {
  try {
    const cm = Number(await (await fetch('/distance')).text());
    info.textContent = cm < 0 ? 'Road clear' : cm < 15 ? `BLOCKED: ${cm} cm` : `Ahead: ${cm} cm`;
  } catch (e) { info.textContent = 'No connection'; }
  setTimeout(status, 400);
}
status();
</script></body></html>
)HTML";

void drive(uint8_t direction) {
  moving = direction;
  int power = direction == STOP ? 0 : speedValue * 4;   // 10-bit PWM
  ledcWrite(PWM1_PIN, power);
  ledcWrite(PWM2_PIN, power);
  digitalWrite(LATCH_PIN, LOW);
  shiftOut(DATA_PIN, CLOCK_PIN, MSBFIRST, direction);
  digitalWrite(LATCH_PIN, HIGH);
}

bool blocked() { return distanceCm > 0 && distanceCm < 15; }

// Drive for a short time; the sender must keep repeating the command
void command(uint8_t direction, int milliseconds) {
  if (direction == FORWARD && blocked()) direction = STOP;
  stopAt = millis() + milliseconds;
  if (direction != moving) Serial.printf("Motors: %d\n", direction);
  drive(direction);
}

void horn() { hornUntil = millis() + 300; ledcWriteTone(BUZZER_PIN, 1500); }

void toggleLights() {
  lightsOn = !lightsOn;
  digitalWrite(LED_A_PIN, lightsOn);
  digitalWrite(LED_B_PIN, lightsOn);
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
  if (key == KEY_OK) command(STOP, 0);
  if (key == KEY_STAR && !held) toggleLights();
  if (key == KEY_HASH && !held) horn();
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
  ledcWrite(SERVO_PIN, 1450L * 65535 / 20000);      // Sensor looks straight ahead
  IrReceiver.begin(IR_PIN, DISABLE_LED_FEEDBACK);

  WiFi.softAP(WIFI_NAME);
  server.on("/", []() { server.send(200, "text/html; charset=utf-8", PAGE); });
  server.on("/drive", handleDrive);
  server.on("/horn", []() { horn(); server.send(200, "text/plain", "ok"); });
  server.on("/lights", []() { toggleLights(); server.send(200, "text/plain", "ok"); });
  server.on("/distance", []() { server.send(200, "text/plain", String(distanceCm)); });
  server.begin();

  Serial.println("\nReady!");
  Serial.printf("1) Join WiFi: %s (no password)\n", WIFI_NAME);
  Serial.printf("2) Open: http://%s\n", WiFi.softAPIP().toString().c_str());
}

void loop() {
  server.handleClient();
  readRemote();

  if (millis() - lastMeasure >= 80) {
    distanceCm = readDistance();
    lastMeasure = millis();
    if (moving == FORWARD && blocked()) drive(STOP);
  }
  if (moving != STOP && (long)(millis() - stopAt) >= 0) drive(STOP);
  if (hornUntil && (long)(millis() - hornUntil) >= 0) {
    ledcWriteTone(BUZZER_PIN, 0);
    hornUntil = 0;
  }
  delay(2);
}
