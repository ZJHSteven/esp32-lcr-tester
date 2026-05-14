#pragma once

#include <Arduino.h>

/*
  文件作用：
  - 本模块负责串口命令行。
  - 它不直接写 GPIO，而是调用测量模块和硬件安全模块。
*/

void printConsoleHelp();
void handleSerialConsole();
bool isAutoResistancePrintEnabled();

