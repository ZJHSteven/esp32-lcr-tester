#pragma once

#include <Arduino.h>
#include "measurement_result.h"

/*
  文件作用：
  - 保存最近 5 次测量结果。
  - 这正好对应方案文档里的“最近 5 次记录”要求。
  - 当前先存内存，不写 Flash；断电丢失是可接受的第一版行为。
*/

void recordsAdd(const MeasurementResult &result);
uint8_t recordsCount();
MeasurementResult recordsGetNewest(uint8_t indexFromNewest);
String recordsToJson();
void printRecords();

