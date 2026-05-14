#pragma once

#include <Arduino.h>
#include "measurement_result.h"

/*
  文件作用：
  - 本模块负责 LC 振荡测频、电感测量和小电容测量。
  - 硬件路径来自最终方案：
    1) 测电感：未知电感 + 继电器接入 Cref=100nF。
    2) 测小电容：未知小电容 + 继电器接入 Lref=1mH。
    3) LM393 把振荡波形整形成方波，送入 GPIO32。
  - 如果没有稳定频率，本模块必须返回 no_frequency，不能伪造测量值。
*/

struct FrequencyResult {
  bool valid;
  uint32_t pulses;
  float frequencyHz;
  const char *status;
};

FrequencyResult measureLcFrequency();
MeasurementResult measureInductorWithCref();
MeasurementResult measureSmallCapacitorWithLref();
void printFrequencyResult(const FrequencyResult &result);

