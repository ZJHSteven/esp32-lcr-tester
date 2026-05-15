#pragma once

#include <Arduino.h>
#include "measurement_result.h"

/*
  文件作用：
  - 本模块负责 AD9833 扫频相位法的第一版 bring-up。
  - 旧 LC 自激/PCNT 方案已经确认不再作为主线；现在的硬件路径是：
    1) AD9833 PGA_OUT 通过 10k 注入 TEST_X；
    2) REF：PGA_OUT 经 100nF 交流耦合 + 1.65V 偏置 + 74HC14 后进 GPIO32；
    3) SENSE：TEST_X 经同样整形后进 GPIO35；
    4) ESP32 MCPWM Capture 用同一个计数器记录两路上升沿时间戳。
  - 当前第一目标是证明 REF/SENSE 两路都有稳定方波，再逐步上负载找谐振。
*/

struct FrequencyResult {
  bool valid;
  uint32_t pulses;
  float frequencyHz;
  const char *status;
};

FrequencyResult measureLcFrequency();
void runPhaseOpenCircuitBringup();
void runPhaseDigitalInputDiagnostic();
void runPhaseLrefInputDiagnostic();
MeasurementResult measureInductorWithCref();
MeasurementResult measureSmallCapacitorWithLref();
void printFrequencyResult(const FrequencyResult &result);
