#pragma once

#include <Arduino.h>
#include "measurement_result.h"

/*
  文件作用：
  - 声明 OLED 显示模块的公开接口。
  - 当前阶段不接实体按键，OLED 只负责显示启动状态、WiFi IP、最近测量结果和最近 5 次记录。
  - 如果硬件没有接 OLED，或者 I2C 扫描不到屏幕，所有显示函数都会自动变成 no-op，不影响串口和 Web。
*/

void initializeDisplayUi();
bool displayUiAvailable();
void displayShowNetworkStatus(const String &mode, const String &ip);
void displayShowMeasurementResult(const MeasurementResult &result);
void displayShowRecords();
void printDisplayStatus();
