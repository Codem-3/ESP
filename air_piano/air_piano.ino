// Project 6: play music by moving your hand in the air.
// Same wiring as parking_sensor: VCC -> 3V3, GND -> GND, Trig -> 26, Echo -> 27

#include <WiFi.h>
#include <WebServer.h>

// No password. The name warns people to stay away (32 characters max)
const char* WIFI_NAME = "NOT WiFi - Loud Music Inside";

const int TRIG_PIN = 26;
const int ECHO_PIN = 27;
const int LED_PIN = 2;

WebServer server(80);

int distanceCm = -1;                   // -1 means no echo
unsigned long lastMeasure = 0;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Air Piano</title>
<style>
body{font-family:sans-serif;text-align:center;background:#14213d;color:#fff;margin:0;padding:20px}
button{font-size:24px;padding:14px 36px;border:0;border-radius:12px}
h1{margin:10px}
canvas{width:100%;max-width:800px;border-radius:12px}
</style></head><body>
<h1>Air Piano</h1>
<h1 id="note" style="font-size:25vw">--</h1>
<p>Move your hand 5 to 45 cm from the sensor</p>
<button id="btn">START</button>
<script>
const notes = ['C4','D4','E4','G4','A4','C5','D5','E5','G5','A5'];
const hertz = [262,294,330,392,440,523,587,659,784,880];
let audio, tone, volume;
btn.onclick = () => {                  // Browsers allow sound only after a click
  if (audio) return;
  audio = new AudioContext();
  tone = audio.createOscillator();
  volume = audio.createGain();
  tone.type = 'triangle';              // Try 'sine', 'square' or 'sawtooth'
  volume.gain.value = 0;
  tone.connect(volume).connect(audio.destination);
  tone.start();
  btn.textContent = 'PLAYING';
};
function play(cm) {
  const on = cm >= 5 && cm < 45;
  const i = Math.floor((cm - 5) / 4);  // A new note every 4 cm
  note.textContent = on ? notes[i] : '--';
  document.body.style.background = on ? `hsl(${i * 36},60%,30%)` : '#14213d';
  if (!audio) return;
  if (on) tone.frequency.setTargetAtTime(hertz[i], audio.currentTime, 0.02);
  volume.gain.setTargetAtTime(on ? 0.3 : 0, audio.currentTime, 0.03);
}
async function update() {
  try { play(Number(await (await fetch('/distance')).text())); }
  catch (e) { play(-1); note.textContent = 'OFFLINE'; }
  setTimeout(update, 70);
}
update();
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
