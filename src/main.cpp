#include <Arduino.h>
#include "ad9833_driver.h"
#include "config.h"
#include "display_ui.h"
#include "hardware_control.h"
#include "measure_resistor.h"
#include "phase_capture.h"
#include "serial_console.h"
#include "web_server.h"

/*
  文件作用：
  - 这是 Arduino 固件入口文件，只保留 setup() / loop() 调度。
  - 旧版把所有逻辑堆在 main.cpp 中，不利于后续继续加 OLED、按键、记录、LC、ESR。
  - 新版把硬件控制、ADC、电阻测量、电容测量、串口命令拆成独立模块；
    main.cpp 只负责把这些模块按顺序启动和周期调用。
*/

/*
  Arduino 初始化入口。
  输入：无。
  输出：无。
  核心逻辑：
  - 启动串口。
  - 初始化所有正式原理图相关 GPIO，并进入安全空闲态。
  - WiFi/Web 默认只登记为“关闭状态”，不在开机时阻塞连接；需要网页调试时再发串口 w。
  - 打印帮助信息，提示当前第一步应在 TEST_X 开路时发送 o 命令。
*/
void setup() {
  Serial.begin(115200);
  delay(1000);

  initializeHardwarePins();
  initializeAd9833Driver();
  initializePhaseCapture();
  initializeDisplayUi();
  initializeWebServer();
  printConsoleHelp();
}

/*
  Arduino 主循环入口。
  输入：无。
  输出：无。
  核心逻辑：
  - 优先处理串口命令。
  - 如果用户开启 m 命令，则每秒自动做一次电阻自动分档测量。
  - 当前 bring-up 默认不开启自动测量，因为你现在 TEST_X 是开路状态，
    默认静默更安全，避免一上电就反复驱动参考支路。
*/
void loop() {
  handleSerialConsole();
  handleWebServer();

  static uint32_t lastAutoPrintMs = 0;
  const uint32_t nowMs = millis();

  if (isAutoResistancePrintEnabled() && nowMs - lastAutoPrintMs >= AUTO_RESISTANCE_PERIOD_MS) {
    lastAutoPrintMs = nowMs;
    measureResistanceAuto();
  }
}
