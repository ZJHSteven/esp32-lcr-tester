#pragma once

#include <Arduino.h>
#include "measurement_result.h"

/*
  文件作用：
  - 本模块实现最终方案第 7 节的“自动识别状态机”。
  - 它不是单纯电阻自动量程，而是按顺序判断 OPEN / R / C / L / 小 C / UNKNOWN。
*/

MeasurementResult identifyComponent();

