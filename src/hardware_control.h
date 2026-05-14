#pragma once

#include <Arduino.h>
#include "config.h"

/*
  文件作用：
  - 本文件声明所有“会真正驱动硬件引脚”的函数。
  - 业务测量模块不直接 pinMode / digitalWrite，而是调用这里的函数。
  - 这样可以保证所有主动支路都有统一安全态，避免调试时误把 TEST_X 短路或误接入 LC 支路。
*/

/*
  RefRange 描述一个参考电阻档位。
  输入/输出：
  - 这是一个只读结构体，用来把“档位名字、GPIO、参考电阻值、用途说明”绑定在一起。
*/
struct RefRange {
  const char *name;
  uint8_t pin;
  float resistanceOhm;
  const char *intendedUse;
};

extern const RefRange RANGE_1M;
extern const RefRange RANGE_100K;
extern const RefRange RANGE_10K;
extern const RefRange RANGE_1K;

void initializeHardwarePins();
void setAllHardwareIdle();
void disableAllReferenceRanges();
void enableReferenceRange(const RefRange &range);
void enableReferenceRangeNoSettle(const RefRange &range);
void setDischargeMos(bool enabled);
void setEsrPulseHighZ();
void setEsrPulseLevel(bool highLevel);
void setRelaysIdle();
void setCrefRelay(bool enabled);
void setLrefRelay(bool enabled);
void setLcFrequencyInputIdle();
void printHardwarePinMap();
