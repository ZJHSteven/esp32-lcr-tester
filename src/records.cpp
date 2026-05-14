#include "records.h"
#include "display_ui.h"

/*
  文件作用：
  - 一个很小的环形缓冲区，用来保存最近 5 次测量。
  - 记录模块不关心结果来自电阻、电容、LC 还是 Web，只保存统一 MeasurementResult。
*/

constexpr uint8_t RECORD_CAPACITY = 5;
static MeasurementResult records[RECORD_CAPACITY];
static uint8_t recordWriteIndex = 0;
static uint8_t recordCount = 0;

void recordsAdd(const MeasurementResult &result) {
  records[recordWriteIndex] = result;
  recordWriteIndex = (recordWriteIndex + 1) % RECORD_CAPACITY;
  if (recordCount < RECORD_CAPACITY) {
    recordCount++;
  }
  displayShowRecords();
}

uint8_t recordsCount() {
  return recordCount;
}

MeasurementResult recordsGetNewest(uint8_t indexFromNewest) {
  if (recordCount == 0 || indexFromNewest >= recordCount) {
    return makeEmptyResult(ComponentType::Unknown, "record_not_found");
  }

  const int newestIndex = (recordWriteIndex + RECORD_CAPACITY - 1) % RECORD_CAPACITY;
  const int targetIndex = (newestIndex + RECORD_CAPACITY - indexFromNewest) % RECORD_CAPACITY;
  return records[targetIndex];
}

String recordsToJson() {
  String json = "[";
  for (uint8_t i = 0; i < recordCount; i++) {
    if (i > 0) {
      json += ",";
    }
    json += measurementToJson(recordsGetNewest(i));
  }
  json += "]";
  return json;
}

void printRecords() {
  Serial.print(F("records_count="));
  Serial.println(recordCount);
  for (uint8_t i = 0; i < recordCount; i++) {
    Serial.print(F("record_newest_index="));
    Serial.print(i);
    Serial.print(F(" | "));
    printMeasurementResult(recordsGetNewest(i));
  }
}
