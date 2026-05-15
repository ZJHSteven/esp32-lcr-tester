#include "web_server.h"
#include <WebServer.h>
#include <WiFi.h>
#include "display_ui.h"
#include "identify.h"
#include "measure_capacitor.h"
#include "measure_esr.h"
#include "measure_lc.h"
#include "measure_resistor.h"
#include "records.h"

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#define HAS_LOCAL_WIFI_SECRETS 1
#else
#define HAS_LOCAL_WIFI_SECRETS 0
#endif

#include "config.h"

/*
  文件作用：
  - ESP32 端 HTTP API。
  - 当前只做 JSON 后端，不把大段前端页面烧进 ESP32，前端放在仓库 web/ 目录由电脑浏览器打开。
  - 这样调试更快，也更容易用脚本直接访问 ESP32 后端做测试。
*/

static WebServer server(80);
static bool webServerStarted = false;
static bool stationConnected = false;
static bool routesRegistered = false;

static void sendCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET,OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

static void sendJson(const String &json) {
  sendCorsHeaders();
  server.send(200, "application/json", json);
}

static void handleOptions() {
  sendCorsHeaders();
  server.send(204);
}

static String ipToString(const IPAddress &ip) {
  return String(ip[0]) + "." + String(ip[1]) + "." + String(ip[2]) + "." + String(ip[3]);
}

String webStatusJson() {
  String json = "{";
  json += "\"webServerStarted\":";
  json += webServerStarted ? "true" : "false";
  json += ",\"stationConnected\":";
  json += stationConnected ? "true" : "false";
  json += ",\"wifiMode\":\"";
  json += stationConnected ? "STA" : "AP";
  json += "\",\"ip\":\"";
  json += stationConnected ? ipToString(WiFi.localIP()) : ipToString(WiFi.softAPIP());
  json += "\",\"records\":";
  json += recordsToJson();
  json += "}";
  return json;
}

static void handleStatus() {
  sendJson(webStatusJson());
}

static void handleIdentify() {
  const MeasurementResult result = identifyComponent();
  sendJson(measurementToJson(result));
}

static void handleResistor() {
  const MeasurementResult result = measureResistanceAsMeasurement();
  recordsAdd(result);
  sendJson(measurementToJson(result));
}

static void handleCapacitor() {
  MeasurementResult result = measureCapacitanceWithRc100kResult();
  if (strcmp(result.status, "ok") == 0) {
    MeasurementResult esr = measureEsrTrend();
    result.esrLevel = esr.esrLevel;
    result.esrPulseMilliVolts = esr.esrPulseMilliVolts;
  }
  recordsAdd(result);
  sendJson(measurementToJson(result));
}

static void handleInductor() {
  const MeasurementResult result = measureInductorWithCref();
  recordsAdd(result);
  sendJson(measurementToJson(result));
}

static void handleSmallCapacitor() {
  const MeasurementResult result = measureSmallCapacitorWithLref();
  recordsAdd(result);
  sendJson(measurementToJson(result));
}

static void handleEsr() {
  const MeasurementResult result = measureEsrTrend();
  recordsAdd(result);
  sendJson(measurementToJson(result));
}

static void handleRecords() {
  sendJson(recordsToJson());
}

static void registerRoutes() {
  if (routesRegistered) {
    return;
  }

  server.on("/api/status", HTTP_OPTIONS, handleOptions);
  server.on("/api/measure/identify", HTTP_OPTIONS, handleOptions);
  server.on("/api/measure/resistor", HTTP_OPTIONS, handleOptions);
  server.on("/api/measure/capacitor", HTTP_OPTIONS, handleOptions);
  server.on("/api/measure/inductor", HTTP_OPTIONS, handleOptions);
  server.on("/api/measure/small-capacitor", HTTP_OPTIONS, handleOptions);
  server.on("/api/measure/esr", HTTP_OPTIONS, handleOptions);
  server.on("/api/records", HTTP_OPTIONS, handleOptions);

  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/measure/identify", HTTP_GET, handleIdentify);
  server.on("/api/measure/resistor", HTTP_GET, handleResistor);
  server.on("/api/measure/capacitor", HTTP_GET, handleCapacitor);
  server.on("/api/measure/inductor", HTTP_GET, handleInductor);
  server.on("/api/measure/small-capacitor", HTTP_GET, handleSmallCapacitor);
  server.on("/api/measure/esr", HTTP_GET, handleEsr);
  server.on("/api/records", HTTP_GET, handleRecords);
  routesRegistered = true;
}

static bool connectStationWifi() {
#if HAS_LOCAL_WIFI_SECRETS
  WiFi.mode(WIFI_STA);
  WiFi.begin(LCR_WIFI_SSID, LCR_WIFI_PASSWORD);
  Serial.print(F("wifi_sta_connecting ssid="));
  Serial.println(LCR_WIFI_SSID);

  const uint32_t startMs = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startMs < 12000) {
    delay(300);
    Serial.print(F("."));
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    stationConnected = true;
    return true;
  }
#endif
  stationConnected = false;
  return false;
}

static void startFallbackAp() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(FALLBACK_AP_SSID, FALLBACK_AP_PASSWORD);
  stationConnected = false;
}

void initializeWebServer() {
  WiFi.mode(WIFI_OFF);
  webServerStarted = false;
  stationConnected = false;
  Serial.println(F("web_status | disabled_on_boot | send w to start WiFi/Web"));
  displayShowNetworkStatus("OFF", "serial-only");
}

void startWebServerOnDemand() {
  if (webServerStarted) {
    printWebStatus();
    return;
  }

  if (!connectStationWifi()) {
    Serial.println(F("wifi_sta_unavailable | starting fallback AP"));
    startFallbackAp();
  }

  registerRoutes();
  server.begin();
  webServerStarted = true;
  printWebStatus();
}

void handleWebServer() {
  if (webServerStarted) {
    server.handleClient();
  }
}

void printWebStatus() {
  if (!webServerStarted) {
    Serial.println(F("web_status | mode=OFF | ip=none | send w to start WiFi/Web"));
    displayShowNetworkStatus("OFF", "serial-only");
    return;
  }

  const String mode = stationConnected ? "STA" : "AP";
  const String ip = stationConnected ? ipToString(WiFi.localIP()) : ipToString(WiFi.softAPIP());

  Serial.print(F("web_status | mode="));
  Serial.print(mode);
  Serial.print(F(" | ip="));
  Serial.println(ip);
  if (!stationConnected) {
    Serial.print(F("fallback_ap_ssid="));
    Serial.print(FALLBACK_AP_SSID);
    Serial.print(F(" | password="));
    Serial.println(FALLBACK_AP_PASSWORD);
  }
  displayShowNetworkStatus(mode, ip);
}
