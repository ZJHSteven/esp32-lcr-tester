#include "measure_lc.h"
#include <driver/pcnt.h>
#include <math.h>
#include "config.h"
#include "hardware_control.h"

/*
  文件作用：
  - 使用 ESP32 的 PCNT 外设统计 GPIO32 上的脉冲数。
  - Arduino-ESP32 当前没有封装 PCNT API，因此这里直接调用 ESP-IDF 的 driver/pcnt.h。
  - 这仍然运行在 Arduino 工程里，只是底层用 ESP32 官方外设驱动。
*/

constexpr pcnt_unit_t LC_PCNT_UNIT = PCNT_UNIT_0;
constexpr pcnt_channel_t LC_PCNT_CHANNEL = PCNT_CHANNEL_0;

/*
  初始化 PCNT。
  输入：无。
  输出：无。
  核心逻辑：
  - 只统计 GPIO32 的上升沿。
  - 不使用控制脚。
  - 设置足够大的计数上限，200ms 内 159kHz 约 31800 个脉冲，不会溢出。
*/
static void configurePcntForLcInput() {
  pcnt_config_t pcntConfig = {};
  pcntConfig.pulse_gpio_num = PIN_LC_FREQ_INPUT;
  pcntConfig.ctrl_gpio_num = PCNT_PIN_NOT_USED;
  pcntConfig.unit = LC_PCNT_UNIT;
  pcntConfig.channel = LC_PCNT_CHANNEL;
  pcntConfig.pos_mode = PCNT_COUNT_INC;
  pcntConfig.neg_mode = PCNT_COUNT_DIS;
  pcntConfig.lctrl_mode = PCNT_MODE_KEEP;
  pcntConfig.hctrl_mode = PCNT_MODE_KEEP;
  pcntConfig.counter_h_lim = 32000;
  pcntConfig.counter_l_lim = 0;

  pcnt_unit_config(&pcntConfig);

  // 简单滤波可以屏蔽极短毛刺；数值过大会吞掉高频，先取保守值。
  pcnt_set_filter_value(LC_PCNT_UNIT, 100);
  pcnt_filter_enable(LC_PCNT_UNIT);
}

/*
  测量 LC 方波频率。
  输入：无。
  输出：FrequencyResult。
  核心逻辑：
  - 清零 PCNT。
  - 等待固定门控时间。
  - 读取脉冲数并换算频率。
*/
FrequencyResult measureLcFrequency() {
  setLcFrequencyInputIdle();
  configurePcntForLcInput();

  pcnt_counter_pause(LC_PCNT_UNIT);
  pcnt_counter_clear(LC_PCNT_UNIT);
  pcnt_counter_resume(LC_PCNT_UNIT);

  delay(LC_GATE_TIME_MS);

  pcnt_counter_pause(LC_PCNT_UNIT);
  int16_t pulseCount = 0;
  pcnt_get_counter_value(LC_PCNT_UNIT, &pulseCount);
  pcnt_counter_clear(LC_PCNT_UNIT);

  FrequencyResult result;
  result.pulses = pulseCount < 0 ? 0 : static_cast<uint32_t>(pulseCount);
  result.frequencyHz = result.pulses * (1000.0f / LC_GATE_TIME_MS);
  result.valid = result.frequencyHz >= LC_MIN_VALID_FREQUENCY_HZ;
  result.status = result.valid ? "ok" : "no_frequency";
  return result;
}

/*
  打印频率测量结果。
  输入：result，频率测量结果。
  输出：串口文本。
*/
void printFrequencyResult(const FrequencyResult &result) {
  Serial.print(F("lc_frequency | pulses="));
  Serial.print(result.pulses);
  Serial.print(F(" | frequency="));
  Serial.print(result.frequencyHz, 2);
  Serial.print(F("Hz | status="));
  Serial.println(result.status);
}

/*
  测电感。
  输入：无。
  输出：MeasurementResult。
  核心逻辑：
  - 释放所有慢速测量支路。
  - 吸合 Cref 继电器，把 100nF 标准电容接入。
  - 从 GPIO32 测频。
  - L = 1 / ((2πf)^2 C)。
*/
MeasurementResult measureInductorWithCref() {
  setAllHardwareIdle();
  setCrefRelay(true);
  delay(120);

  const FrequencyResult frequency = measureLcFrequency();
  printFrequencyResult(frequency);

  MeasurementResult result = makeEmptyResult(ComponentType::Inductor, frequency.status);
  result.frequencyHz = frequency.frequencyHz;

  if (frequency.valid) {
    const float omega = 2.0f * PI * frequency.frequencyHz;
    const float inductanceHenry = 1.0f / (omega * omega * LC_CREF_FARAD);
    result.value = inductanceHenry * 1000.0f;
    result.unit = "mH";
    result.status = "ok";
  }

  setRelaysIdle();
  return result;
}

/*
  测小电容。
  输入：无。
  输出：MeasurementResult。
  核心逻辑：
  - 吸合 Lref 继电器，把 1mH 标准电感接入。
  - 从 GPIO32 测频。
  - C = 1 / ((2πf)^2 L)。
*/
MeasurementResult measureSmallCapacitorWithLref() {
  setAllHardwareIdle();
  setLrefRelay(true);
  delay(120);

  const FrequencyResult frequency = measureLcFrequency();
  printFrequencyResult(frequency);

  MeasurementResult result = makeEmptyResult(ComponentType::SmallCapacitor, frequency.status);
  result.frequencyHz = frequency.frequencyHz;

  if (frequency.valid) {
    const float omega = 2.0f * PI * frequency.frequencyHz;
    const float capacitanceFarad = 1.0f / (omega * omega * LC_LREF_HENRY);
    result.value = capacitanceFarad * 1000000000.0f;
    result.unit = "nF";
    result.status = "ok";
  }

  setRelaysIdle();
  return result;
}

