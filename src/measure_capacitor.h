#pragma once

#include <Arduino.h>
#include "measurement_result.h"

/*
  文件作用：
  - 本模块负责 GPIO16 自动放电 + GPIO26/100kΩ RC 充电测电容。
  - 当前优先覆盖 1uF~100uF 的大电容 bring-up，不处理 100pF 小电容。
*/

void measureCapacitanceWithRc100k();
MeasurementResult measureCapacitanceWithRc100kResult();
MeasurementResult measureCapacitanceWithRc100kResult(uint32_t timeoutUs);
float getRcAdcFullScaleMilliVolts();
float getRcOpenCapacitanceOffsetUf();
void calibrateRcOpenVoltage();
void calibrateRcOpenCapacitanceOffset();
