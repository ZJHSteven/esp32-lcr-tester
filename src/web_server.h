#pragma once

#include <Arduino.h>

/*
  文件作用：
  - 提供 ESP32 WiFi + HTTP JSON API。
  - 电脑端前端页面只需要填 ESP32 IP，就能访问这些 API。
*/

void initializeWebServer();
void startWebServerOnDemand();
void handleWebServer();
void printWebStatus();
String webStatusJson();
