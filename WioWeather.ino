// WioWeather: Wio Terminal で天気を表示し続けるスケッチ
// 天気データ: Open-Meteo (APIキー不要)  https://open-meteo.com/
// 必要ライブラリ: Seeed Arduino rpcWiFi 一式, Seeed Arduino FS, ArduinoJson (v7)
// 上ボタン(KEY A)を押すとすぐに再取得します。
//
// 設定は microSD のルートに置いた config.txt から読みます (TOML 風の key = value)。
// 書き方は同じフォルダの config.txt.example を参照。

#include <rpcWiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TFT_eSPI.h>
#include <Seeed_Arduino_FS.h>
#include <WiFiUdp.h>
#include <time.h>
#include "WeatherIcons.h"
#include "JmaRootCA.h"
#include "Backlight.h"

const char* CONFIG_PATH = "/config.txt";

// ===== 設定 (config.txt から読み込む) =====
struct Config {
  String wifiSsid;
  String wifiPass;
  String place = "";                          // 画面に出す地名 (英数字のみ)
  float lat = NAN;                            // 緯度
  float lon = NAN;                            // 経度
  String amedasId;                            // 気象庁アメダスの地点番号 (空なら使わない)
  unsigned long intervalMs = 15UL * 60 * 1000;  // 更新間隔 (既定 15分)
  int dimStart = 22;                          // この時刻から暗くする (時, -1 で無効)
  int dimEnd = 6;                             // この時刻に明るく戻す (時)
  int dimLevel = 10;                          // 夜の明るさ (0..100 %)
  int brightLevel = 100;                      // 昼の明るさ (0..100 %)
};
Config cfg;
// ==========================================

TFT_eSPI tft;
unsigned long lastFetch = 0;
bool firstFetch = true;
bool hasData = false;
void drawPage();

// ===== 時計 (NTP) =====
const char* NTP_SERVER = "ntp.nict.jp";
const long TZ_OFFSET_SEC = 9 * 3600;               // JST
const unsigned long NTP_RESYNC_MS = 60UL * 60 * 1000;  // 1時間ごとに合わせ直す
time_t ntpEpoch = 0;          // 最後に合わせた時の UNIX 時刻 (UTC)
unsigned long ntpMillis = 0;  // その時の millis()
int shownMinute = -1;         // 画面に出している分 (変わったら描き直す)

const int FORECAST_DAYS = 3;  // 今日・明日・明後日

struct DayForecast {
  String date;  // "2026-12-21"
  int code;
  float tmax, tmin;
  int rainProb;  // 降水確率 (%), 不明なら -1
  String sunrise, sunset;  // "2026-12-21T06:47"
  float uvMax;             // UV 指数の最大値, 不明なら NAN
};

struct Weather {
  float temp, wind;
  float feelsLike;  // 体感温度 (Open-Meteo のモデル値)
  int rainNext6h;   // これから6時間の降水確率の最大 (%), 不明なら -1
  int humidity, code;
  bool isDay;
  String time;  // "2026-12-21T10:00"
  bool observed;  // true: 気温・湿度・風はアメダスの観測値
  DayForecast days[FORECAST_DAYS];  // [0] が今日
};

// 画面 (5方向スイッチの左右で切り替え)
enum Page { PAGE_NOW, PAGE_FORECAST, PAGE_DETAIL, PAGE_COUNT };
int page = PAGE_NOW;
Weather wx;               // 最後に取れた天気
bool lastFailed = false;  // 直近の更新が失敗したか

// WMO weather code -> 表示用テキストと色
const char* codeText(int c) {
  if (c == 0) return "Clear";
  if (c <= 2) return "Partly cloudy";
  if (c == 3) return "Cloudy";
  if (c == 45 || c == 48) return "Fog";
  if (c >= 51 && c <= 57) return "Drizzle";
  if (c >= 61 && c <= 67) return "Rain";
  if (c >= 71 && c <= 77) return "Snow";
  if (c >= 80 && c <= 82) return "Showers";
  if (c >= 85 && c <= 86) return "Snow showers";
  if (c >= 95) return "Thunderstorm";
  return "Unknown";
}

uint16_t codeColor(int c) {
  if (c <= 1) return TFT_ORANGE;
  if (c <= 3 || c == 45 || c == 48) return TFT_LIGHTGREY;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return TFT_WHITE;
  if (c >= 95) return TFT_YELLOW;
  return TFT_CYAN;  // 雨系
}

void showMessage(const char* msg, uint16_t color = TFT_WHITE) {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(color, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(msg, 160, 120, 4);
}

// ===== ウォッチドッグ =====
// rpcWiFi の通信が固まって処理が返ってこなくなっても、約16秒で自動的に再起動する。
// 長くかかる処理の途中では feedWatchdog() を呼ぶこと。
void startWatchdog() {
  WDT->CTRLA.reg = 0;
  while (WDT->SYNCBUSY.reg);
  WDT->CONFIG.reg = WDT_CONFIG_PER_CYC16384;  // 1.024kHz で 16384 サイクル ≒ 16秒
  WDT->CTRLA.reg = WDT_CTRLA_ENABLE;
  while (WDT->SYNCBUSY.reg);
}

void feedWatchdog() {
  if (!WDT->CTRLA.bit.ENABLE) return;
  while (WDT->SYNCBUSY.reg);
  WDT->CLEAR.reg = WDT_CLEAR_CLEAR_KEY;
}

// ウォッチドッグに餌をやりながら待つ
void waitMs(unsigned long ms) {
  unsigned long start = millis();
  while (millis() - start < ms) {
    feedWatchdog();
    delay(ms - (millis() - start) > 100 ? 100 : 10);
  }
}

// 行の前後の空白を取る
static String trimmed(const String& s) {
  String t = s;
  t.trim();
  return t;
}

// TOML 風の値を取り出す: "文字列" / 'リテラル' / 数値。引用符の外の # 以降はコメント
static String parseValue(const String& raw) {
  String v = trimmed(raw);
  if (v.length() == 0) return v;
  char q = v[0];
  if (q == '"' || q == '\'') {
    String out;
    for (unsigned int i = 1; i < v.length(); i++) {
      char c = v[i];
      if (c == q) return out;
      if (q == '"' && c == '\\' && i + 1 < v.length()) {
        char n = v[++i];
        if (n == 'n') out += '\n';
        else if (n == 't') out += '\t';
        else out += n;  // \" や \\ など
        continue;
      }
      out += c;
    }
    return out;  // 閉じ引用符なし: そのまま使う
  }
  int hash = v.indexOf('#');
  if (hash >= 0) v = trimmed(v.substring(0, hash));
  return v;
}

// microSD の config.txt を読む。失敗理由は err に入れる
bool loadConfig(String& err) {
  if (!SD.begin(SDCARD_SS_PIN, SDCARD_SPI, 4000000UL)) {
    err = "No microSD card";
    return false;
  }
  File f = SD.open(CONFIG_PATH, FILE_READ);
  if (!f) {
    err = "config.txt not found";
    return false;
  }
  while (f.available()) {
    String line = trimmed(f.readStringUntil('\n'));
    if (line.length() == 0 || line[0] == '#' || line[0] == '[') continue;
    int eq = line.indexOf('=');
    if (eq < 0) continue;
    String key = trimmed(line.substring(0, eq));
    String val = parseValue(line.substring(eq + 1));
    if      (key == "wifi_ssid")    cfg.wifiSsid = val;
    else if (key == "wifi_pass")    cfg.wifiPass = val;
    else if (key == "place")        cfg.place = val;
    else if (key == "lat")          cfg.lat = val.toFloat();
    else if (key == "lon")          cfg.lon = val.toFloat();
    else if (key == "amedas_id")    cfg.amedasId = val;
    else if (key == "interval_min") {
      long m = val.toInt();
      if (m >= 1) cfg.intervalMs = (unsigned long)m * 60 * 1000;
    }
    else if (key == "dim_start")    cfg.dimStart = val.toInt();
    else if (key == "dim_end")      cfg.dimEnd = val.toInt();
    else if (key == "dim_level")    cfg.dimLevel = constrain(val.toInt(), 0, 100);
    else if (key == "bright_level") cfg.brightLevel = constrain(val.toInt(), 0, 100);
    else Serial.printf("config: unknown key '%s'\n", key.c_str());
  }
  f.close();

  if (cfg.wifiSsid.length() == 0) { err = "wifi_ssid missing"; return false; }
  if (isnan(cfg.lat) || isnan(cfg.lon)) { err = "lat / lon missing"; return false; }
  Serial.printf("config: ssid=[%s](%u) pass=(%u chars) place=%s lat=%.4f lon=%.4f amedas=%s interval=%lumin\n",
                cfg.wifiSsid.c_str(), cfg.wifiSsid.length(), cfg.wifiPass.length(), cfg.place.c_str(), cfg.lat, cfg.lon,
                cfg.amedasId.length() ? cfg.amedasId.c_str() : "-", cfg.intervalMs / 60000);
  return true;
}

// 設定の SSID のうち、一番電波の強い 2.4GHz の AP を探す
bool findBestAP(int32_t& ch, uint8_t* bssid) {
  int n = WiFi.scanNetworks();
  int bestRssi = -1000;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) != cfg.wifiSsid) continue;
    int c = WiFi.channel(i);
    if (c > 14) continue;  // 5GHz は rpcWiFi で繋がらないことがあるので避ける
    if (WiFi.RSSI(i) > bestRssi) {
      bestRssi = WiFi.RSSI(i);
      ch = c;
      memcpy(bssid, WiFi.BSSID(i), 6);
    }
  }
  WiFi.scanDelete();
  return bestRssi > -1000;
}

bool connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (!hasData) showMessage("Connecting WiFi...");
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(500);
  // メッシュ (Deco 等) では同じ SSID が 2.4GHz/5GHz・複数の AP に出ていて、
  // SSID だけで begin すると繋がらないことがある。
  // スキャンして一番強い 2.4GHz の AP を BSSID 指定で選ぶ (無ければ SSID のみ)。
  // 起動直後の最初の begin は rpcWiFi では必ず失敗する (約5秒で WL_CONNECT_FAILED が返る)。
  // begin がその場で失敗を返したら待たずにすぐ begin し直す。
  for (int attempt = 1; attempt <= 4 && WiFi.status() != WL_CONNECTED; attempt++) {
    feedWatchdog();
    int32_t ch = 0;
    uint8_t bssid[6];
    bool found = findBestAP(ch, bssid);
    feedWatchdog();
    for (int tryNo = 1; tryNo <= 2; tryNo++) {
      Serial.printf("WiFi begin (attempt %d-%d)", attempt, tryNo);
      wl_status_t r;
      if (found) {
        Serial.printf(" ch=%d bssid=%02X:%02X:%02X:%02X:%02X:%02X\n", (int)ch,
                      bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
        r = WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str(), ch, bssid);
      } else {
        Serial.println(" (SSID only)");
        r = WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
      }
      feedWatchdog();
      if (r == WL_CONNECTED) break;
      if (r == WL_CONNECT_FAILED) {
        Serial.println("  begin failed, retry now");
        continue;
      }
      // まだ接続中なら最大10秒待つ
      for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) waitMs(250);
      if (WiFi.status() == WL_CONNECTED) break;
    }
    if (WiFi.status() == WL_CONNECTED) break;
    Serial.printf("  status=%d\n", WiFi.status());
    WiFi.disconnect();
    waitMs(500);
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.printf("WiFi connect failed (status=%d)\n", WiFi.status());
    return false;
  }
  Serial.print("WiFi connected: ");
  Serial.println(WiFi.localIP());
  return true;
}

// NTP サーバから UNIX 時刻 (UTC) を取る。失敗したら 0
time_t queryNtp() {
  WiFiUDP udp;
  if (!udp.begin(2390)) return 0;
  uint8_t pkt[48] = {0};
  pkt[0] = 0b11100011;  // LI=3, Version=4, Mode=3 (client)
  time_t result = 0;
  for (int attempt = 0; attempt < 3 && result == 0; attempt++) {
    udp.beginPacket(NTP_SERVER, 123);
    udp.write(pkt, sizeof(pkt));
    udp.endPacket();
    unsigned long start = millis();
    while (millis() - start < 1500) {
      if (udp.parsePacket() >= 48) {
        uint8_t res[48];
        udp.read(res, sizeof(res));
        uint32_t secs1900 = (uint32_t)res[40] << 24 | (uint32_t)res[41] << 16 |
                            (uint32_t)res[42] << 8 | res[43];
        if (secs1900 > 2208988800UL) result = secs1900 - 2208988800UL;
        break;
      }
      delay(10);
    }
  }
  udp.stop();
  return result;
}

// 未同期 or 前回から1時間経っていたら NTP で合わせる (WiFi 接続中に呼ぶ)
void syncClockIfNeeded() {
  if (ntpEpoch != 0 && millis() - ntpMillis < NTP_RESYNC_MS) return;
  time_t t = queryNtp();
  if (t == 0) {
    Serial.println("NTP failed");
    return;
  }
  ntpEpoch = t;
  ntpMillis = millis();
  shownMinute = -1;  // すぐ描き直す
  Serial.printf("NTP synced: %lu\n", (unsigned long)t);
}

// 現在の日本時間。未同期なら false
bool localNow(struct tm& out) {
  if (ntpEpoch == 0) return false;
  time_t t = ntpEpoch + (millis() - ntpMillis) / 1000 + TZ_OFFSET_SEC;
  gmtime_r(&t, &out);
  return true;
}

// 右上の時計と日付を描く
void drawClock() {
  static const char* WDAY[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  struct tm t;
  char hm[8], md[16];
  if (localNow(t)) {
    snprintf(hm, sizeof(hm), "%02d:%02d", t.tm_hour, t.tm_min);
    snprintf(md, sizeof(md), "%d/%d %s", t.tm_mon + 1, t.tm_mday, WDAY[t.tm_wday]);
    shownMinute = t.tm_hour * 60 + t.tm_min;
  } else {
    strcpy(hm, "--:--");
    md[0] = 0;
  }
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextPadding(76);
  tft.drawString(hm, 310, 8, 4);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.setTextPadding(70);
  tft.drawString(md, 236, 14, 2);
  tft.setTextPadding(0);
}

// 右下の小さな状態表示 ("upd 10:00" / "update failed")
void drawStatus(const String& text, uint16_t color) {
  tft.setTextDatum(BR_DATUM);
  tft.setTextColor(color, TFT_BLACK);
  tft.setTextPadding(110);
  tft.drawString(text, 310, 235, 2);
  tft.setTextPadding(0);
}

bool fetchWeather(Weather& w) {
  char url[512];
  snprintf(url, sizeof(url),
           "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,wind_speed_10m,is_day"
           "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset,uv_index_max"
           "&hourly=precipitation_probability&forecast_hours=6"
           "&wind_speed_unit=ms&timezone=Asia%%2FTokyo&forecast_days=%d",
           cfg.lat, cfg.lon, FORECAST_DAYS);

  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(10000);
  http.begin(url);
  int status = http.GET();
  if (status != 200) {
    Serial.printf("HTTP error: %d\n", status);
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);
  if (err) {
    Serial.print("JSON error: ");
    Serial.println(err.c_str());
    return false;
  }

  JsonObject cur = doc["current"];
  JsonObject day = doc["daily"];
  w.temp     = cur["temperature_2m"];
  w.humidity = cur["relative_humidity_2m"];
  w.code     = cur["weather_code"];
  w.wind     = cur["wind_speed_10m"];
  w.feelsLike = cur["apparent_temperature"] | NAN;
  // hourly は forecast_hours=6 で「今の時間帯から6時間分」だけ返ってくる
  w.rainNext6h = -1;
  for (JsonVariant v : doc["hourly"]["precipitation_probability"].as<JsonArray>()) {
    if (!v.isNull() && v.as<int>() > w.rainNext6h) w.rainNext6h = v.as<int>();
  }
  w.isDay    = (cur["is_day"] | 1) != 0;
  w.time     = cur["time"].as<String>();
  for (int i = 0; i < FORECAST_DAYS; i++) {
    DayForecast& d = w.days[i];
    d.date     = day["time"][i].as<String>();
    d.code     = day["weather_code"][i] | -1;
    d.tmax     = day["temperature_2m_max"][i] | NAN;
    d.tmin     = day["temperature_2m_min"][i] | NAN;
    d.rainProb = day["precipitation_probability_max"][i] | -1;
    d.sunrise  = day["sunrise"][i].as<String>();
    d.sunset   = day["sunset"][i].as<String>();
    d.uvMax    = day["uv_index_max"][i] | NAN;
  }
  w.observed = false;
  return true;
}

// HTTPS で GET して本文を返す (失敗したら空)
String httpsGet(const String& url) {
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(10000);
  if (!http.begin(url, JMA_ROOT_CA)) return "";
  int status = http.GET();
  String body;
  if (status == 200) body = http.getString();
  else Serial.printf("HTTPS error %d: %s\n", status, url.c_str());
  http.end();
  return body;
}

// 気象庁アメダスの最新観測値で 気温・湿度・風 を上書きする。失敗したら w はそのまま
bool fetchAmedas(Weather& w) {
  if (cfg.amedasId.length() == 0) return false;
  // 最新の観測時刻 例: "2026-12-21T16:20:00+09:00"
  String latest = httpsGet("https://www.jma.go.jp/bosai/amedas/data/latest_time.txt");
  latest.trim();
  if (latest.length() < 16) return false;
  String ymd = latest.substring(0, 4) + latest.substring(5, 7) + latest.substring(8, 10);
  int hour = latest.substring(11, 13).toInt();
  String key = ymd + latest.substring(11, 13) + latest.substring(14, 16) + "00";

  // 地点ごとのデータは 3時間単位のファイルに 10分ごとの観測が入っている
  char url[120];
  snprintf(url, sizeof(url), "https://www.jma.go.jp/bosai/amedas/data/point/%s/%s_%02d.json",
           cfg.amedasId.c_str(), ymd.c_str(), hour / 3 * 3);
  feedWatchdog();
  String body = httpsGet(url);
  feedWatchdog();
  if (body.length() == 0) return false;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);
  if (err) {
    Serial.printf("AMeDAS JSON error: %s\n", err.c_str());
    return false;
  }
  JsonObject obs = doc[key];
  if (obs.isNull()) {
    Serial.printf("AMeDAS: no data for %s\n", key.c_str());
    return false;
  }
  // 値は [値, 品質フラグ] の配列。欠測なら null
  if (obs["temp"][0].isNull()) return false;
  w.temp = obs["temp"][0];
  if (!obs["humidity"][0].isNull()) w.humidity = obs["humidity"][0];
  if (!obs["wind"][0].isNull())     w.wind = obs["wind"][0];
  w.time = latest.substring(0, 16);
  w.observed = true;
  Serial.printf("AMeDAS %s: temp=%.1f hum=%d wind=%.1f\n", key.c_str(), w.temp, w.humidity, w.wind);
  return true;
}

// "2026-12-22" の曜日 (0=日曜)。Sakamoto の方法
int weekdayOf(const String& date) {
  static const int T[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int y = date.substring(0, 4).toInt(), m = date.substring(5, 7).toInt(), d = date.substring(8, 10).toInt();
  if (m < 1 || m > 12) return 0;
  if (m < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + T[m - 1] + d) % 7;
}

// 気温を小数1桁の文字列に。-0.04 などが "-0.0" にならないようにする。NAN は "--"
void fmtTemp(char* buf, size_t size, float v) {
  if (isnan(v)) { snprintf(buf, size, "--"); return; }
  if (fabsf(v) < 0.05f) v = 0.0f;
  snprintf(buf, size, "%.1f", v);
}

// 画面1: 今の天気
void drawNow(const Weather& w) {
  char buf[48];
  const DayForecast& today = w.days[0];

  // 天気
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(codeColor(w.code), TFT_BLACK);
  tft.drawString(codeText(w.code), 10, 45, 4);

  // 天気アイコン (右側)
  icons::draw(tft, 262, 88, w.code, w.isDay);

  // 気温 (7セグ風フォント)
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  fmtTemp(buf, sizeof(buf), w.temp);
  int x = 10 + tft.drawString(buf, 10, 85, 7);
  tft.drawString("C", x + 6, 85, 4);

  // 下段: 最高/最低, 降水確率, 湿度, 風
  char t[12];
  tft.setTextColor(TFT_RED, TFT_BLACK);
  fmtTemp(t, sizeof(t), today.tmax);
  snprintf(buf, sizeof(buf), "H %s", t);
  tft.drawString(buf, 10, 150, 4);
  tft.setTextColor(0x867D, TFT_BLACK);
  fmtTemp(t, sizeof(t), today.tmin);
  snprintf(buf, sizeof(buf), "L %s", t);
  tft.drawString(buf, 88, 150, 4);

  // 降水確率: これから6時間の最大 (1日の最大だと過ぎた時間の雨も入るため)
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  if (w.rainNext6h >= 0) snprintf(buf, sizeof(buf), "Rain 6h %d%%", w.rainNext6h);
  else snprintf(buf, sizeof(buf), "Rain 6h --");
  tft.setTextDatum(TR_DATUM);
  tft.drawString(buf, 310, 150, 4);
  tft.setTextDatum(TL_DATUM);

  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  snprintf(buf, sizeof(buf), "Humidity %d%%   Wind %.1f m/s", w.humidity, w.wind);
  tft.drawString(buf, 10, 200, 2);
}

// 画面2: 3日予報 (3列)
void drawForecast(const Weather& w) {
  static const char* WDAY[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  char buf[24];
  const int colW = 320 / FORECAST_DAYS;
  for (int i = 0; i < FORECAST_DAYS; i++) {
    const DayForecast& d = w.days[i];
    int cx = colW * i + colW / 2;

    // 列の区切り線
    if (i > 0) tft.drawFastVLine(colW * i, 38, 180, 0x2945);

    // 日付
    tft.setTextDatum(TC_DATUM);
    if (i == 0) {
      tft.setTextColor(TFT_WHITE, TFT_BLACK);
      tft.drawString("Today", cx, 38, 2);
    } else {
      int wd = weekdayOf(d.date);
      snprintf(buf, sizeof(buf), "%s %d/%d", WDAY[wd],
               d.date.substring(5, 7).toInt(), d.date.substring(8, 10).toInt());
      tft.setTextColor(wd == 0 ? 0xFB2C : wd == 6 ? 0x867D : TFT_LIGHTGREY, TFT_BLACK);
      tft.drawString(buf, cx, 38, 2);
    }

    // アイコン
    icons::draw(tft, cx, 96, d.code, true);

    // 最高 (上) / 最低 (下)。小数1桁だと1行に並べると列幅 (106px) を超えることがあるので2段にする
    char t[12];
    tft.setTextDatum(TC_DATUM);
    fmtTemp(t, sizeof(t), d.tmax);
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.drawString(t, cx, 148, 4);
    fmtTemp(t, sizeof(t), d.tmin);
    tft.setTextColor(0x867D, TFT_BLACK);
    tft.drawString(t, cx, 174, 4);

    // 降水確率
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    if (d.rainProb >= 0) snprintf(buf, sizeof(buf), "Rain %d%%", d.rainProb);
    else snprintf(buf, sizeof(buf), "Rain --");
    tft.drawString(buf, cx, 202, 2);
  }
}

// "2026-12-21T06:47" → 分 (0..1439)。読めなければ -1
int minutesOf(const String& iso) {
  if (iso.length() < 16) return -1;
  return iso.substring(11, 13).toInt() * 60 + iso.substring(14, 16).toInt();
}

// UV 指数の区分 (WHO)
const char* uvLabel(float uv) {
  if (uv < 3) return "Low";
  if (uv < 6) return "Moderate";
  if (uv < 8) return "High";
  if (uv < 11) return "Very high";
  return "Extreme";
}

uint16_t uvColor(float uv) {
  if (uv < 3) return 0x4E8A;    // 緑
  if (uv < 6) return TFT_YELLOW;
  if (uv < 8) return TFT_ORANGE;
  if (uv < 11) return TFT_RED;
  return 0xB81F;                // 紫
}

// 詳細画面の1行: 左に項目名、右に値
void detailRow(int y, const char* label, const String& value, uint16_t color) {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString(label, 20, y, 4);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(color, TFT_BLACK);
  tft.drawString(value, 300, y, 4);
}

// 画面3: 詳細 (体感温度, 日の出/日の入り, 日の長さ, UV)
void drawDetail(const Weather& w) {
  const DayForecast& today = w.days[0];
  char buf[32];

  fmtTemp(buf, sizeof(buf), w.feelsLike);
  if (!isnan(w.feelsLike)) strcat(buf, " C");
  detailRow(46, "Feels like", buf, TFT_WHITE);

  String rise = today.sunrise.length() >= 16 ? today.sunrise.substring(11, 16) : "--:--";
  String set  = today.sunset.length() >= 16 ? today.sunset.substring(11, 16) : "--:--";
  detailRow(80, "Sunrise", rise, TFT_ORANGE);
  detailRow(112, "Sunset", set, 0xFC9F);

  int r = minutesOf(today.sunrise), st = minutesOf(today.sunset);
  if (r >= 0 && st > r) snprintf(buf, sizeof(buf), "%dh %02dm", (st - r) / 60, (st - r) % 60);
  else strcpy(buf, "--");
  detailRow(144, "Daylight", buf, TFT_WHITE);

  if (isnan(today.uvMax)) detailRow(176, "UV max", "--", TFT_WHITE);
  else {
    snprintf(buf, sizeof(buf), "%.0f %s", today.uvMax, uvLabel(today.uvMax));
    detailRow(176, "UV max", buf, uvColor(today.uvMax));
  }
}

// 下中央: いまどの画面かを示す点
void drawPageDots() {
  for (int i = 0; i < PAGE_COUNT; i++) {
    int x = 160 + (i * 2 - (PAGE_COUNT - 1)) * 7;
    if (i == page) tft.fillCircle(x, 228, 3, TFT_WHITE);
    else tft.drawCircle(x, 228, 3, TFT_DARKGREY);
  }
}

// 右下の状態表示 (データ時刻 or 失敗)
void drawCurrentStatus() {
  if (lastFailed) {
    drawStatus("update failed", TFT_RED);
    return;
  }
  String hhmm = wx.time.length() >= 16 ? wx.time.substring(11, 16) : wx.time;
  drawStatus((wx.observed ? "AMeDAS " : "upd ") + hhmm, TFT_DARKGREY);
}

// 今の画面を全部描き直す
void drawPage() {
  if (!hasData) return;
  tft.fillScreen(TFT_BLACK);

  // 上段: 地名と時計 (全画面共通)
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(cfg.place, 10, 8, 4);
  drawClock();

  if (page == PAGE_FORECAST) drawForecast(wx);
  else if (page == PAGE_DETAIL) drawDetail(wx);
  else drawNow(wx);

  drawPageDots();
  drawCurrentStatus();
}

const int MAX_FAILS_BEFORE_RESET = 3;  // 連続でこの回数失敗したら再起動して立て直す
int consecutiveFails = 0;

void refreshWeather() {
  lastFetch = millis();
  firstFetch = false;
  Weather w;
  feedWatchdog();
  bool connected = connectWiFi();
  feedWatchdog();
  if (connected) syncClockIfNeeded();
  feedWatchdog();
  if (connected && fetchWeather(w)) {
    feedWatchdog();
    fetchAmedas(w);  // 失敗しても Open-Meteo の値で表示する
    wx = w;
    hasData = true;
    lastFailed = false;
    consecutiveFails = 0;
    drawPage();
    return;
  }

  consecutiveFails++;
  Serial.printf("refresh failed (%d in a row)\n", consecutiveFails);
  if (consecutiveFails >= MAX_FAILS_BEFORE_RESET) {
    Serial.println("too many failures, restarting");
    delay(100);
    NVIC_SystemReset();
  }
  if (hasData) {
    // 前回の天気は残したまま、右下に小さくエラーを出す
    lastFailed = true;
    drawCurrentStatus();
  } else {
    showMessage("WiFi / fetch failed", TFT_RED);
  }
}

// ===== バックライト =====
const unsigned long WAKE_MS = 30UL * 1000;  // 夜にボタンを押したら30秒だけ明るくする
unsigned long wakeUntil = 0;
int currentBacklight = -1;

// 今の時刻が「暗くする時間帯」か (dimStart..dimEnd、日をまたいでもよい)
bool inDimHours() {
  struct tm t;
  if (cfg.dimStart < 0 || !localNow(t)) return false;
  int h = t.tm_hour;
  if (cfg.dimStart == cfg.dimEnd) return false;
  if (cfg.dimStart < cfg.dimEnd) return h >= cfg.dimStart && h < cfg.dimEnd;
  return h >= cfg.dimStart || h < cfg.dimEnd;  // 例: 22..6
}

void updateBacklight() {
  bool awake = wakeUntil != 0 && (long)(wakeUntil - millis()) > 0;
  int level = (inDimHours() && !awake) ? cfg.dimLevel : cfg.brightLevel;
  if (level != currentBacklight) {
    backlight::set(level);
    currentBacklight = level;
  }
}

// ボタンが「押された瞬間」だけ true を返す (押しっぱなしで連続反応しない)
struct Button {
  int pin;
  bool prev;
  unsigned long lastChange;
  bool pressed() {
    bool now = digitalRead(pin) == LOW;
    bool fired = false;
    if (now != prev && millis() - lastChange > 30) {  // 30ms のチャタリング除け
      lastChange = millis();
      fired = now;
      prev = now;
    }
    return fired;
  }
};
Button btnRefresh = {WIO_KEY_A, false, 0};
Button btnLeft    = {WIO_5S_LEFT, false, 0};
Button btnRight   = {WIO_5S_RIGHT, false, 0};

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) delay(10);  // USB シリアルの接続を少し待つ
  pinMode(WIO_KEY_A, INPUT_PULLUP);
  pinMode(WIO_5S_LEFT, INPUT_PULLUP);
  pinMode(WIO_5S_RIGHT, INPUT_PULLUP);
  tft.begin();
  tft.setRotation(3);
  backlight::begin(100);
  showMessage("Starting...");

  String err;
  if (!loadConfig(err)) {
    Serial.printf("config error: %s\n", err.c_str());
    showMessage(err.c_str(), TFT_RED);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.drawString("Put config.txt on microSD and reset", 160, 160, 2);
    while (true) delay(1000);
  }
  backlight::set(cfg.brightLevel);
  currentBacklight = cfg.brightLevel;
  startWatchdog();
}

void loop() {
  if (firstFetch || millis() - lastFetch >= cfg.intervalMs) {
    refreshWeather();
  }
  feedWatchdog();
  bool anyPress = false;
  if (btnRefresh.pressed()) { anyPress = true; refreshWeather(); }
  // 左右で画面をめくる (端まで行ったら反対側に戻る)
  int step = 0;
  if (btnLeft.pressed()) step = -1;
  if (btnRight.pressed()) step = +1;
  if (step != 0) anyPress = true;
  if (anyPress) wakeUntil = millis() + WAKE_MS;
  if (step != 0) {
    page = (page + step + PAGE_COUNT) % PAGE_COUNT;
    drawPage();
  }
  // 分が変わったら時計だけ描き直す
  struct tm t;
  if (hasData && localNow(t) && t.tm_hour * 60 + t.tm_min != shownMinute) drawClock();
  updateBacklight();
  delay(50);
}
