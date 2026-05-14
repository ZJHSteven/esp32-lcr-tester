#pragma once

#include <Arduino.h>

/*
  文件作用：
  - 定义全项目统一的测量结果结构。
  - 串口、Web API、最近 5 次记录都用这个结构，避免每个模块各说各话。
  - 对初学者来说，统一结果模型也最方便调试：每次测量都有 type/value/unit/status/rawJson。
*/

enum class ComponentType {
  Unknown,
  Open,
  Short,
  Resistor,
  Capacitor,
  Inductor,
  SmallCapacitor
};

enum class EsrLevel {
  Unknown,
  Low,
  Mid,
  High
};

struct MeasurementResult {
  ComponentType type;
  float value;
  const char *unit;
  const char *status;
  float frequencyHz;
  float esrPulseMilliVolts;
  EsrLevel esrLevel;
  uint32_t timestampMs;
};

MeasurementResult makeEmptyResult(ComponentType type, const char *status);
const char *componentTypeToText(ComponentType type);
const char *esrLevelToText(EsrLevel level);
String measurementToJson(const MeasurementResult &result);
void printMeasurementResult(const MeasurementResult &result);

