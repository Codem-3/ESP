// Project 8: Morse messages.
// Short touch on pin 4 = dot, long touch = dash. Stop for a moment to finish a letter.

#include <WiFi.h>
#include <WebServer.h>

// No password. The name warns people to stay away (32 characters max)
const char* WIFI_NAME = "NOT WiFi - Secret Agents";

const int TOUCH_PIN = 4;
const int LED_PIN = 2;

const unsigned long DASH_MS = 300;     // Touch this long or longer = dash
const unsigned long LETTER_MS = 900;   // Pause that ends a letter
const unsigned long WORD_MS = 2500;    // Pause that adds a space

const char* CODES[] = {".-","-...","-.-.","-..",".","..-.","--.","....","..",".---","-.-",".-..","--",
  "-.","---",".--.","--.-",".-.","...","-","..-","...-",".--","-..-","-.--","--..",
  "-----",".----","..---","...--","....-",".....","-....","--...","---..","----."};
const char* LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

WebServer server(80);
int threshold = 0;
String symbols = "";                   // Dots and dashes of the current letter
String message = "";
bool wasTouched = false;
unsigned long changedAt = 0;

const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Morse</title>
<style>
body{font-family:monospace;text-align:center;background:#111;color:#3f6;padding:20px}
#symbols{font-size:60px;min-height:70px}
#message{font-size:44px;min-height:60px;word-break:break-all}
button{font-size:20px;padding:12px 30px;border:0;border-radius:10px}
table{margin:30px auto;font-size:20px}td{padding:2px 16px}
</style></head><body>
<h1>Morse Messages</h1>
<div id="symbols"></div>
<div id="message"></div>
<button onclick="fetch('/clear')">Clear</button>
<table id="chart"></table>
<script>
const codes = ".- -... -.-. -.. . ..-. --. .... .. .--- -.- .-.. -- -. --- .--. --.- .-. ... - ..- ...- .-- -..- -.-- --..".split(' ');
let rows = '';
codes.forEach((code, i) => {
  if (i % 4 === 0) rows += '<tr>';
  rows += '<td>' + String.fromCharCode(65 + i) + ' ' + code + '</td>';
});
chart.innerHTML = rows;
async function update() {
  try {
    const [s, m] = (await (await fetch('/data')).text()).split('|');
    symbols.textContent = s;
    message.textContent = m;
  } catch (e) { symbols.textContent = 'OFFLINE'; }
  setTimeout(update, 150);
}
update();
</script></body></html>
)HTML";

char decode(const String& code) {
  for (int i = 0; i < 36; i++) {
    if (code == CODES[i]) return LETTERS[i];
  }
  return '?';
}

void showPage() { server.send(200, "text/html; charset=utf-8", PAGE); }
void sendData() { server.send(200, "text/plain", symbols + "|" + message); }
void clearAll() { symbols = ""; message = ""; server.send(200, "text/plain", "OK"); }

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(LED_PIN, OUTPUT);

  long total = 0;                      // Do not touch while starting
  for (int i = 0; i < 50; i++) {
    total += touchRead(TOUCH_PIN);
    delay(10);
  }
  threshold = (total / 50) * 85 / 100;

  WiFi.softAP(WIFI_NAME);
  server.on("/", showPage);
  server.on("/data", sendData);
  server.on("/clear", clearAll);
  server.begin();

  Serial.println("\nReady!");
  Serial.printf("1) Join WiFi: %s (no password)\n", WIFI_NAME);
  Serial.printf("2) Open: http://%s\n", WiFi.softAPIP().toString().c_str());
}

void loop() {
  server.handleClient();

  bool touched = touchRead(TOUCH_PIN) < threshold;
  unsigned long now = millis();
  digitalWrite(LED_PIN, touched);

  if (touched != wasTouched) {
    if (!touched) {                    // Finger left: was it a dot or a dash?
      symbols += (now - changedAt < DASH_MS) ? "." : "-";
    }
    wasTouched = touched;
    changedAt = now;
  }

  if (!touched && symbols.length() > 0 && now - changedAt > LETTER_MS) {
    char letter = decode(symbols);
    message += letter;
    Serial.printf("%s = %c   message: %s\n", symbols.c_str(), letter, message.c_str());
    symbols = "";
  }
  if (!touched && message.length() > 0 && !message.endsWith(" ") && now - changedAt > WORD_MS) {
    message += " ";
  }
  if (message.length() > 100) message.remove(0, 1);
  delay(10);
}
