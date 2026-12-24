// Project 1: control the blue LED from your phone.
// The board makes its own WiFi network, so no router or internet is needed.
#include <WiFi.h>
#include <WebServer.h>

const char* WIFI_NAME = "I Promise Not WiFi(Stay Away)";   // Name of the WiFi network your phone will join
const char* WIFI_PASS = "esp32test";   // At least 8 characters

const int LED_PIN = 2;                 // The blue LED on the board

WebServer server(80);                  // 80 is the normal port for web pages

int brightness = 0;                    // 0 = off, 255 = full
bool blinking = false;
int blinkSpeed = 10000;                  // Milliseconds. Smaller = faster

// The page your phone shows
const char PAGE[] = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32</title>
<style>
body{font-family:sans-serif;text-align:center;background:#14213d;color:#fff;padding:24px}
button{font-size:22px;width:100%;padding:18px;margin:8px 0;border:0;border-radius:12px;color:#fff}
input{width:100%;margin:20px 0}
</style></head><body>
<h1>Control Your LED</h1>
<button style="background:#2a9d4a" onclick="send('/on')">On</button>
<button style="background:#c0392b" onclick="send('/off')">Off</button>
<button style="background:#2471a3" onclick="send('/blink')">Blink</button>
<p>Brightness</p>
<input type="range" min="0" max="255" value="255" onchange="send('/level?value='+this.value)">
<p id="msg"></p>
<script>
function send(path){
  fetch(path).then(r=>r.text()).then(t=>msg.textContent=t)
             .catch(()=>msg.textContent='No connection to the board');
}
</script></body></html>
)HTML";

// Send a short answer to the phone and print it on the computer too
void reply(const char* text) {
  Serial.println(text);
  server.send(200, "text/plain; charset=utf-8", text);
}

void showPage()  { server.send(200, "text/html; charset=utf-8", PAGE); }
void turnOn()    { blinking = false; brightness = 255; reply("ON"); }
void turnOff()   { blinking = false; brightness = 0;   reply("OFF"); }
void startBlink(){ blinking = true;  reply("BLINK"); }

void setLevel() {
  blinking = false;
  brightness = constrain(server.arg("value").toInt(), 0, 255);
  reply("LEVEL CHANGED");
}

// Runs once when the board starts
void setup() {
  Serial.begin(115200);
  delay(1000);
  ledcAttach(LED_PIN, 5000, 8);        // PWM: lets us change the brightness

  WiFi.softAP(WIFI_NAME);   // Create the WiFi network

  server.on("/", showPage);            // Which function runs for each address
  server.on("/on", turnOn);
  server.on("/off", turnOff);
  server.on("/blink", startBlink);
  server.on("/level", setLevel);
  server.begin();

  Serial.println("\nReady!");
  Serial.printf("1) Join WiFi: %s  password: %s\n", WIFI_NAME, WIFI_PASS);
  Serial.printf("2) Open: http://%s\n", WiFi.softAPIP().toString().c_str());
}

// Runs again and again, forever
void loop() {
  server.handleClient();               // Did the phone ask for something?

  if (blinking) {
    bool lit = (millis() / blinkSpeed) % 2;
    ledcWrite(LED_PIN, lit ? 255 : 0);
  } else {
    ledcWrite(LED_PIN, brightness);
  }
  delay(2);
}
