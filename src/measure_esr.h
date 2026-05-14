#pragma once

#include <Arduino.h>
#include "measurement_result.h"

/*
  文件作用：
  - 本模块负责 ESR 趋势测量。
  - 按方案文档，ESR 不是精密欧姆表，只输出 LOW / MID / HIGH 趋势。
*/

MeasurementResult measureEsrTrend();

