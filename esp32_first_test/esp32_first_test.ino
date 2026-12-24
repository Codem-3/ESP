// First ESP32 test: no parts or wires needed, only the USB cable.
#include <WiFi.h>

const int LED_PIN = 2;    // On-board blue LED on many boards (some have none)
const int BOOT_BTN = 0;   // The BOOT button already on the board

void scanWifi() {
  Serial.println("\nScanning WiFi...");
  int n = WiFi.scanNetworks();
  Serial.printf("Networks found: %d\n", n);
  for (int i = 0; i < n; i++) {
    Serial.printf("  %d) %s  (%d dBm)\n", i + 1, WiFi.SSID(i).c_str(), (int)WiFi.RSSI(i));
  }
  WiFi.scanDelete();
  Serial.println("Press BOOT to scan again.");
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BOOT_BTN, INPUT_PULLUP);

  Serial.println("\n=== ESP32 is working! ===");
  Serial.printf("Chip:  %s, %d cores, %d MHz\n", ESP.getChipModel(),
                (int)ESP.getChipCores(), (int)ESP.getCpuFreqMHz());
  Serial.printf("Flash: %d MB\n", (int)(ESP.getFlashChipSize() / (1024 * 1024)));

  WiFi.mode(WIFI_STA);
  scanWifi();
}

void loop() {
  digitalWrite(LED_PIN, (millis() / 500) % 2);   // On 0.5 s, off 0.5 s
  if (digitalRead(BOOT_BTN) == LOW) {
    scanWifi();
  }
  delay(20);
}
