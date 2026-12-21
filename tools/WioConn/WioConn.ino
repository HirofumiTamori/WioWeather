#include <rpcWiFi.h>
const char* SSID_ = "YourSSID";      // 試すときに書き換える
const char* PASS_ = "YourPassword";  // (保存しないこと)
bool waitConn(int ms) {
  for (int i = 0; i < ms / 250; i++) { if (WiFi.status() == WL_CONNECTED) return true; delay(250); }
  return WiFi.status() == WL_CONNECTED;
}
void tryBegin(const char* label, int32_t ch, const uint8_t* bssid) {
  WiFi.disconnect(); delay(500);
  Serial.printf("== %s ch=%d\n", label, (int)ch);
  int r = bssid ? WiFi.begin(SSID_, PASS_, ch, bssid) : WiFi.begin(SSID_, PASS_);
  bool ok = waitConn(10000);
  Serial.printf("   begin=%d final=%d %s\n", r, WiFi.status(), ok ? "CONNECTED" : "fail");
  if (ok) { Serial.print("   ip="); Serial.println(WiFi.localIP()); }
}
void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) delay(10);
  WiFi.mode(WIFI_STA); WiFi.disconnect(); delay(500);
  int n = WiFi.scanNetworks();
  uint8_t b24[6] = {0}, b5[6] = {0}; int c24 = 0, c5 = 0; int r24 = -999, r5 = -999;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) != SSID_) continue;
    int ch = WiFi.channel(i), rs = WiFi.RSSI(i);
    uint8_t* b = WiFi.BSSID(i);
    Serial.printf("  ch=%d rssi=%d bssid=%02X:%02X:%02X:%02X:%02X:%02X\n", ch, rs, b[0],b[1],b[2],b[3],b[4],b[5]);
    if (ch <= 14 && rs > r24) { r24 = rs; c24 = ch; memcpy(b24, b, 6); }
    if (ch > 14 && rs > r5) { r5 = rs; c5 = ch; memcpy(b5, b, 6); }
  }
  tryBegin("plain begin after scan", 0, nullptr);
  if (c24) tryBegin("bssid 2.4GHz", c24, b24);
  if (c5)  tryBegin("bssid 5GHz", c5, b5);
  Serial.println("== done");
}
void loop() { delay(1000); }
