#pragma once

#include <Arduino.h>

/*
  文件作用：
  - 本模块封装 ESP32 MCPWM Capture 双通道相位捕获。
  - REF_CAPTURE 和 SENSE_CAPTURE 都由 74HC14 输出 3.3V 方波；
    MCPWM 在两路上升沿到来时记录同一个硬件计数器的时间戳。
  - 上层测量模块只关心“频率是否有效、相位是多少、两路边沿有没有来”。
*/

struct PhaseCaptureSample {
  bool valid;
  bool refOk;
  bool senseOk;
  uint32_t refEvents;
  uint32_t senseEvents;
  float expectedFrequencyHz;
  float measuredFrequencyHz;
  float phaseDeg;
  float refPeriodTicks;
  int32_t phaseTicks;
  const char *status;
};

void initializePhaseCapture();
void reattachPhaseCaptureInputs();
void resetPhaseCaptureCounters();
PhaseCaptureSample samplePhaseAtFrequency(float expectedFrequencyHz, uint16_t sampleWindowMs);
void printPhaseCaptureSample(const char *label, const PhaseCaptureSample &sample);
