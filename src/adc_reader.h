#pragma once

#include <Arduino.h>
#include "config.h"

/*
  文件作用：
  - 本模块只负责读取 TEST_X 的 ADC 电压。
  - 它不判断这是电阻、电容、开路还是短路；判断逻辑放在测量模块里。
  - 这样分层后，后续如果把 ESP32 内置 ADC 换成 ADS1115，主测量逻辑不用大改。
*/

struct AdcSample {
  uint16_t raw;
  uint16_t milliVolts;
  float linearMilliVolts;
};

AdcSample readAdcAverage();
uint16_t readAdcMilliVoltsFast();
void printAdcSample(const AdcSample &sample);

