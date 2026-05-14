#include "adc_reader.h"

/*
  文件作用：
  - 这里封装 ESP32 ADC1 的读取。
  - 当前使用 Arduino-ESP32 的 analogRead() 和 analogReadMilliVolts()。
  - raw 与 mV 同时打印，是为了 bring-up 时判断“是 ADC 校准问题，还是真实接线问题”。
*/

/*
  读取 TEST_X 的平均 ADC 值。
  输入：无，固定读取 GPIO34。
  输出：AdcSample，包含 raw、校准毫伏值和线性估算毫伏值。
  核心逻辑：
  - raw 用来观察 ADC 是否接近 0 或饱和。
  - milliVolts 是 Arduino-ESP32 校准后的结果，当前用于公式计算。
  - linearMilliVolts 只做 debug，对照 raw 与校准 mV 是否差得离谱。
*/
AdcSample readAdcAverage() {
  uint32_t rawSum = 0;
  uint32_t mvSum = 0;

  for (uint16_t i = 0; i < ADC_AVERAGE_SAMPLE_COUNT; i++) {
    rawSum += analogRead(PIN_ADC_TEST_X);
    mvSum += analogReadMilliVolts(PIN_ADC_TEST_X);
    delay(ADC_AVERAGE_SAMPLE_DELAY_MS);
  }

  AdcSample sample;
  sample.raw = rawSum / ADC_AVERAGE_SAMPLE_COUNT;
  sample.milliVolts = mvSum / ADC_AVERAGE_SAMPLE_COUNT;
  sample.linearMilliVolts = sample.raw * GPIO_HIGH_MV / ADC_RAW_FULL_SCALE;
  return sample;
}

/*
  快速读取一次 TEST_X 毫伏值。
  输入：无。
  输出：当前 TEST_X 电压，单位 mV。
  核心逻辑：
  - RC 计时不能每个点都 128 次平均，否则采样本身会拖慢计时。
  - 因此电容充电过程只用单点快速读数。
*/
uint16_t readAdcMilliVoltsFast() {
  return analogReadMilliVolts(PIN_ADC_TEST_X);
}

/*
  打印 ADC 样本。
  输入：sample，一次 ADC 采样结果。
  输出：串口文本。
*/
void printAdcSample(const AdcSample &sample) {
  Serial.print(F("raw="));
  Serial.print(sample.raw);
  Serial.print(F(" | mv_cal="));
  Serial.print(sample.milliVolts);
  Serial.print(F("mV | mv_linear="));
  Serial.print(sample.linearMilliVolts, 1);
  Serial.print(F("mV"));
}

