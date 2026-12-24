// Project 5: parking sensor with a web page (colors and sound).
// Same wiring as parking_sensor: VCC -> 3V3, GND -> GND, Trig -> 26, Echo -> 27

#include <WiFi.h>
#include <WebServer.h>

// No password. The name warns people to stay away (32 characters max)
const char* WIFI_NAME = "NOT WiFi - Private Lab Keep Out";

const int TRIG_PIN = 26;
const int ECHO_PIN = 27;
const int LED_PIN = 2;

WebServer server(80);

int distanceCm = -1;                   // -1 means no echo
unsigned long lastMeasure = 0;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Parking</title>
<style>
body{font-family:sans-serif;text-align:center;background:#444;color:#fff;margin:0;padding:40px;min-height:100vh;box-sizing:border-box}
#num{font-size:30vw;margin:0}
button{font-size:26px;padding:16px 40px;border:0;border-radius:12px}
</style></head><body>
<h1 id="state">Waiting...</h1>
<p id="num">--</p>
<button id="btn">Sound ON</button>
<script>
let audio = null, cm = -1;
btn.onclick = () => {                  // Browsers allow sound only after a click
  if (audio) { audio.close(); audio = null; btn.textContent = 'Sound ON'; return; }
  audio = new AudioContext();
  btn.textContent = 'Sound OFF';
};
function beep(seconds) {
  if (!audio) return;
  const tone = audio.createOscillator(), volume = audio.createGain();
  tone.frequency.value = 900;
  volume.gain.value = 0.2;
  tone.connect(volume).connect(audio.destination);
  tone.start();
  tone.stop(audio.currentTime + seconds);
}
function show(color, text) {
  document.body.style.background = color;
  state.textContent = text;
}
async function update() {
  try {
    cm = Number(await (await fetch('/distance')).text());
    num.textContent = cm < 0 ? '--' : cm;
    if (cm < 0 || cm > 50) show('#2a9d4a', 'SAFE');
    else if (cm > 20)      show('#d4a017', 'GETTING CLOSE');
    else if (cm > 7)       show('#e67e22', 'CAREFUL');
    else                   show('#c0392b', 'STOOOP!');
  } catch (e) { cm = -1; show('#444', 'No connection to the board'); }
  setTimeout(update, 200);
}
function beepLoop() {                  // Closer = less time between beeps
  let wait = 200;
  if (cm >= 0 && cm <= 50) {
    beep(cm <= 7 ? 0.2 : 0.08);
    wait = cm <= 7 ? 180 : 100 + cm * 14;
  }
  setTimeout(beepLoop, wait);
}
update();
beepLoop();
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

  // Measure 10 times a second without stopping the web server
  if (millis() - lastMeasure >= 100) {
    lastMeasure = millis();
    distanceCm = readDistance();
    digitalWrite(LED_PIN, distanceCm >= 0 && distanceCm <= 20);
  }
  delay(2);
}
