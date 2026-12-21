// WeatherIcons.h: WMO weather code から天気アイコンを図形で描く
// 使う前に TFT_eSPI.h を include しておくこと。
// アイコンは中心 (cx, cy) から おおよそ ±45px の範囲に描かれる。
#pragma once
#include <math.h>

namespace icons {

// 色 (RGB565)
const uint16_t SUN       = 0xFFE0;  // 黄
const uint16_t SUN_RAY   = 0xFD20;  // 橙
const uint16_t MOON      = 0xFF95;  // 淡い黄
const uint16_t CLOUD     = 0xD69A;  // 明るい灰
const uint16_t CLOUD_BK  = 0x8410;  // 奥の雲 / 雨雲
const uint16_t STORM     = 0x6B4D;  // 雷雲
const uint16_t RAIN      = 0x5DBF;  // 水色
const uint16_t SNOW      = 0xFFFF;  // 白
const uint16_t BOLT      = 0xFFE0;  // 稲妻
const uint16_t FOG       = 0xAD55;  // 霧
const uint16_t BG        = 0x0000;  // 背景 (黒)

enum Kind { CLEAR, PARTLY, CLOUDY, FOG_, DRIZZLE, RAIN_, SNOW_, SHOWERS, SNOW_SHOWERS, THUNDER, UNKNOWN };

inline Kind kindOf(int c) {
  if (c == 0 || c == 1) return CLEAR;   // 1 = 晴れ (少し雲)
  if (c == 2) return PARTLY;
  if (c == 3) return CLOUDY;
  if (c == 45 || c == 48) return FOG_;
  if (c >= 51 && c <= 57) return DRIZZLE;
  if (c >= 61 && c <= 67) return RAIN_;
  if (c >= 71 && c <= 77) return SNOW_;
  if (c >= 80 && c <= 82) return SHOWERS;
  if (c == 85 || c == 86) return SNOW_SHOWERS;
  if (c >= 95) return THUNDER;
  return UNKNOWN;
}

// 太さ w の線 (端は丸)
inline void thickLine(TFT_eSPI& g, float x0, float y0, float x1, float y1, float w, uint16_t col) {
  float dx = x1 - x0, dy = y1 - y0;
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 0.5f) { g.fillCircle(x0, y0, w / 2, col); return; }
  float nx = -dy / len * w / 2, ny = dx / len * w / 2;
  g.fillTriangle(x0 + nx, y0 + ny, x0 - nx, y0 - ny, x1 + nx, y1 + ny, col);
  g.fillTriangle(x0 - nx, y0 - ny, x1 - nx, y1 - ny, x1 + nx, y1 + ny, col);
  g.fillCircle(x0, y0, w / 2, col);
  g.fillCircle(x1, y1, w / 2, col);
}

// 太陽: 半径 r の円 + 光線 8本。behind=true なら雲に隠れる右・右下・下の光線を省く
inline void sun(TFT_eSPI& g, int cx, int cy, int r, bool behind = false) {
  for (int i = 0; i < 8; i++) {
    if (behind && i <= 2) continue;  // i*45°: 0=右, 1=右下, 2=下
    float a = i * PI / 4;
    float ca = cosf(a), sa = sinf(a);
    thickLine(g, cx + ca * (r + 6), cy + sa * (r + 6),
                 cx + ca * (r + 6 + r * 0.6f), cy + sa * (r + 6 + r * 0.6f),
                 r > 15 ? 5 : 3, SUN_RAY);
  }
  g.fillCircle(cx, cy, r, SUN);
}

// 三日月: 円を背景色の円で欠けさせる
inline void moon(TFT_eSPI& g, int cx, int cy, int r) {
  g.fillCircle(cx, cy, r, MOON);
  g.fillCircle(cx + r * 0.55f, cy - r * 0.35f, r * 0.85f, BG);
}

// 雲: 中心 (cx, cy), 幅 約 4.6*s, 高さ 約 2.9*s。pad > 0 で背景色の縁取り
inline void cloud(TFT_eSPI& g, int cx, int cy, float s, uint16_t col, int pad = 0) {
  g.fillCircle(cx - 1.25f * s, cy + 0.35f * s, 0.95f * s + pad, col);
  g.fillCircle(cx + 0.1f * s, cy - 0.45f * s, 1.3f * s + pad, col);
  g.fillCircle(cx + 1.35f * s, cy + 0.35f * s, 0.95f * s + pad, col);
  // 3つの円の下側をつなぐ底面
  int bx = cx - 1.25f * s, by = cy + 0.35f * s - pad;
  int bw = 2.6f * s, bh = 0.95f * s + 2 * pad;
  g.fillRect(bx, by, bw, bh, col);
}

// 縁取り付きの雲 (後ろの絵と重なっても形が分かるように)
inline void cloudOutlined(TFT_eSPI& g, int cx, int cy, float s, uint16_t col) {
  cloud(g, cx, cy, s, BG, 3);
  cloud(g, cx, cy, s, col);
}

// 雨粒 n 本 (斜めの線)
inline void drops(TFT_eSPI& g, int cx, int top, int n, int len, int w) {
  int gap = 16;
  int x0 = cx - (n - 1) * gap / 2;
  for (int i = 0; i < n; i++) {
    int x = x0 + i * gap;
    int y = top + (i % 2) * 6;
    thickLine(g, x, y, x - len * 0.35f, y + len, w, RAIN);
  }
}

// 雪の結晶 (3本の線が交差)
inline void flake(TFT_eSPI& g, int x, int y, int r) {
  for (int i = 0; i < 3; i++) {
    float a = i * PI / 3 + PI / 2;
    thickLine(g, x + cosf(a) * r, y + sinf(a) * r, x - cosf(a) * r, y - sinf(a) * r, 2, SNOW);
  }
}

inline void flakes(TFT_eSPI& g, int cx, int top, int n) {
  int gap = 20;
  int x0 = cx - (n - 1) * gap / 2;
  for (int i = 0; i < n; i++) flake(g, x0 + i * gap, top + 7 + (i % 2) * 8, 6);
}

// 稲妻
inline void bolt(TFT_eSPI& g, int x, int y) {
  g.fillTriangle(x + 4, y, x - 10, y + 22, x + 2, y + 20, BOLT);
  g.fillTriangle(x + 2, y + 16, x - 4, y + 40, x + 12, y + 14, BOLT);
  g.fillTriangle(x + 4, y, x + 12, y + 14, x - 2, y + 20, BOLT);
}

// 霧: 横長の棒
inline void fogBars(TFT_eSPI& g, int cx, int cy) {
  for (int i = 0; i < 4; i++) {
    int w = (i % 2) ? 62 : 74;
    int x = cx - w / 2 + ((i % 2) ? 6 : -2);
    g.fillRoundRect(x, cy - 24 + i * 15, w, 7, 3, FOG);
  }
}

// 太陽 or 月 (小さめ、雲の後ろ用)
inline void sky(TFT_eSPI& g, int cx, int cy, int r, bool day) {
  if (day) sun(g, cx, cy, r, true);
  else moon(g, cx, cy, r + 2);
}

// 天気アイコンを描く。day=false なら晴れ系は月になる
inline void draw(TFT_eSPI& g, int cx, int cy, int code, bool day) {
  switch (kindOf(code)) {
    case CLEAR:
      if (day) sun(g, cx, cy, 22);
      else moon(g, cx, cy, 28);
      break;
    case PARTLY:
      sky(g, cx - 14, cy - 16, 16, day);
      cloudOutlined(g, cx + 6, cy + 10, 15, CLOUD);
      break;
    case CLOUDY:
      cloud(g, cx + 12, cy - 12, 12, CLOUD_BK);
      cloudOutlined(g, cx - 4, cy + 8, 15, CLOUD);
      break;
    case FOG_:
      fogBars(g, cx, cy);
      break;
    case DRIZZLE:
      cloud(g, cx, cy - 12, 15, CLOUD);
      drops(g, cx, cy + 14, 3, 8, 3);
      break;
    case RAIN_:
      cloud(g, cx, cy - 12, 15, CLOUD_BK);
      drops(g, cx, cy + 14, 4, 16, 4);
      break;
    case SNOW_:
      cloud(g, cx, cy - 12, 15, CLOUD);
      flakes(g, cx, cy + 14, 3);
      break;
    case SHOWERS:
      sky(g, cx - 18, cy - 22, 13, day);
      cloudOutlined(g, cx + 4, cy - 6, 14, CLOUD_BK);
      drops(g, cx + 4, cy + 20, 3, 14, 4);
      break;
    case SNOW_SHOWERS:
      sky(g, cx - 18, cy - 22, 13, day);
      cloudOutlined(g, cx + 4, cy - 6, 14, CLOUD);
      flakes(g, cx + 4, cy + 18, 3);
      break;
    case THUNDER:
      cloud(g, cx, cy - 14, 15, STORM);
      bolt(g, cx + 2, cy + 8);
      break;
    default:
      g.drawCircle(cx, cy, 24, CLOUD);
      g.drawString("?", cx, cy, 4);
      break;
  }
}

}  // namespace icons
