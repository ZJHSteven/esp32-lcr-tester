#pragma once

#include <Arduino.h>
#include "adc_reader.h"
#include "hardware_control.h"
#include "measurement_result.h"

/*
  文件作用：
  - 本模块负责电阻分压测量，以及当前 TEST_X 开路 bring-up 自检。
  - 它只使用硬件控制模块提供的“启用某个参考档”能力，不直接操作 GPIO。
*/

struct ResistanceResult {
  RefRange range;
  AdcSample sample;
  float resistanceOhm;
  float ratio;
  bool valid;
  const char *status;
};

ResistanceResult measureResistanceOnRange(const RefRange &range);
ResistanceResult measureResistanceAutoResult();
MeasurementResult measureResistanceAsMeasurement();
void printResistanceResult(const ResistanceResult &result);
void measureResistanceAuto();
void runOpenCircuitSelfTest();
void runAllRangeResistanceDiagnostic();
