#include <rpcWiFi.h>
void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) delay(10);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(500);
}
void loop() {
  int n = WiFi.scanNetworks();
  Serial.printf("scan: %d networks\n", n);
  for (int i = 0; i < n; i++)
    Serial.printf("  [%s] rssi=%d ch=%d enc=%d\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i), WiFi.encryptionType(i));
  delay(10000);
}
