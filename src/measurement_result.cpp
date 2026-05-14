#include "measurement_result.h"

/*
  文件作用：
  - 这里实现统一测量结果的文本化和 JSON 化。
  - ESP32 上不用复杂 JSON 库，手写固定字段 JSON 更轻、更可控。
*/

MeasurementResult makeEmptyResult(ComponentType type, const char *status) {
  MeasurementResult result;
  result.type = type;
  result.value = 0.0f;
  result.unit = "";
  result.status = status;
  result.frequencyHz = 0.0f;
  result.esrPulseMilliVolts = 0.0f;
  result.esrLevel = EsrLevel::Unknown;
  result.timestampMs = millis();
  return result;
}

const char *componentTypeToText(ComponentType type) {
  switch (type) {
    case ComponentType::Open:
      return "OPEN";
    case ComponentType::Short:
      return "SHORT";
    case ComponentType::Resistor:
      return "RESISTOR";
    case ComponentType::Capacitor:
      return "CAPACITOR";
    case ComponentType::Inductor:
      return "INDUCTOR";
    case ComponentType::SmallCapacitor:
      return "SMALL_CAPACITOR";
    case ComponentType::Unknown:
    default:
      return "UNKNOWN";
  }
}

const char *esrLevelToText(EsrLevel level) {
  switch (level) {
    case EsrLevel::Low:
      return "LOW";
    case EsrLevel::Mid:
      return "MID";
    case EsrLevel::High:
      return "HIGH";
    case EsrLevel::Unknown:
    default:
      return "UNKNOWN";
  }
}

String measurementToJson(const MeasurementResult &result) {
  String json = "{";
  json += "\"type\":\"";
  json += componentTypeToText(result.type);
  json += "\",\"value\":";
  json += String(result.value, 6);
  json += ",\"unit\":\"";
  json += result.unit;
  json += "\",\"status\":\"";
  json += result.status;
  json += "\",\"frequencyHz\":";
  json += String(result.frequencyHz, 2);
  json += ",\"esrPulseMilliVolts\":";
  json += String(result.esrPulseMilliVolts, 2);
  json += ",\"esrLevel\":\"";
  json += esrLevelToText(result.esrLevel);
  json += "\",\"timestampMs\":";
  json += String(result.timestampMs);
  json += "}";
  return json;
}

void printMeasurementResult(const MeasurementResult &result) {
  Serial.print(F("measurement | type="));
  Serial.print(componentTypeToText(result.type));
  Serial.print(F(" | value="));
  Serial.print(result.value, 6);
  Serial.print(result.unit);
  Serial.print(F(" | status="));
  Serial.print(result.status);
  Serial.print(F(" | frequency="));
  Serial.print(result.frequencyHz, 2);
  Serial.print(F("Hz | esr="));
  Serial.print(esrLevelToText(result.esrLevel));
  Serial.print(F(" | esr_pulse="));
  Serial.print(result.esrPulseMilliVolts, 2);
  Serial.println(F("mV"));
}

