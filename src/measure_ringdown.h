#pragma once

#include <Arduino.h>
#include "measurement_result.h"

/*
  文件作用：
  - 本文件声明“敲钟法 / 衰减振铃法”的实验接口。
  - 它不是当前最终自动识别流程的一部分，只用于验证：
    1) 复用 GPIO17 + 220Ω ESR 脉冲能不能给 LC 回路一个初始能量；
    2) Lref=1mH 与当前 DUT 小电容能不能在 TEST_X 上产生可被 LM393/GPIO32 捕捉的衰减振荡；
    3) 如果能捕捉到周期，按 LC 公式反推出电容值是否接近真实值。
*/

MeasurementResult measureSmallCapacitorByRingdownExperiment();
