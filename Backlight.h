// Backlight.h: Wio Terminal の LCD バックライト (PC05) の明るさを変える
//
// PC05 は普通の PWM (analogWrite) が使えないピンなので、Seeed 公式サンプルと同じく
//   TC0 (8bit PWM) → CCL LUT0 → EVSYS → PORT のイベント出力 で PC05 を駆動する。
// PWM 周波数: 120MHz / 16 / 101 ≒ 74kHz (ちらつきなし)
#pragma once

namespace backlight {

const uint8_t MAX = 100;  // 明るさは 0..100 (%)

inline void begin(uint8_t level = MAX) {
  // 周辺クロック (GCLK0 = 120MHz)
  GCLK->PCHCTRL[9].reg = GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN;   // TC0, TC1
  while (!GCLK->PCHCTRL[9].bit.CHEN);
  GCLK->PCHCTRL[11].reg = GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN;  // EVSYS チャネル0
  while (!GCLK->PCHCTRL[11].bit.CHEN);
  GCLK->PCHCTRL[33].reg = GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN;  // CCL
  while (!GCLK->PCHCTRL[33].bit.CHEN);
  MCLK->APBAMASK.bit.TC0_ = 1;
  MCLK->APBBMASK.bit.EVSYS_ = 1;
  MCLK->APBCMASK.bit.CCL_ = 1;

  // PORT: PC05 を出力にして、イベント0 の値をそのまま出す
  PORT->Group[2].DIRSET.reg = (1 << 5);
  PORT->Group[2].EVCTRL.reg = 0x85;  // PORTEI0=1, EVACT0=OUT, PID0=5 (PC05)

  // EVSYS: チャネル0 = CCL_LUTOUT0 (非同期) → ユーザ PORT_EV0
  EVSYS->USER[1].reg = 0x01;
  EVSYS->Channel[0].CHANNEL.reg = 0x74 | (0x02 << 8);

  // CCL: LUT0 = 入力0 (TC0 の WO0) をそのまま出力、イベント出力あり
  CCL->CTRL.reg = CCL_CTRL_SWRST;
  CCL->SEQCTRL[0].reg = 0;
  CCL->LUTCTRL[0].reg = (0xAAu << 24) | (1u << 22) | (0x6 << 8) | (1 << 1);
  CCL->CTRL.reg = CCL_CTRL_ENABLE;

  // TC0: 8bit 通常 PWM, 周期 MAX, デューティ CC0
  TC0->COUNT8.CTRLA.reg = TC_CTRLA_SWRST;
  while (TC0->COUNT8.SYNCBUSY.bit.SWRST);
  TC0->COUNT8.CTRLA.reg = TC_CTRLA_MODE_COUNT8 | TC_CTRLA_PRESCALER_DIV16 | TC_CTRLA_PRESCSYNC_PRESC;
  TC0->COUNT8.WAVE.reg = TC_WAVE_WAVEGEN_NPWM;
  TC0->COUNT8.PER.reg = MAX;
  TC0->COUNT8.CC[0].reg = level > MAX ? MAX : level;
  TC0->COUNT8.CC[1].reg = 0;
  TC0->COUNT8.INTFLAG.reg = 0x33;
  while (TC0->COUNT8.SYNCBUSY.reg);
  TC0->COUNT8.CTRLA.bit.ENABLE = 1;
  while (TC0->COUNT8.SYNCBUSY.bit.ENABLE);
}

// 明るさ 0..100
inline void set(uint8_t level) {
  if (level > MAX) level = MAX;
  TC0->COUNT8.CC[0].reg = level;
  while (TC0->COUNT8.SYNCBUSY.bit.CC0);
}

}  // namespace backlight
