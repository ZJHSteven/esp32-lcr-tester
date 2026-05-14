#pragma once

#include <Arduino.h>

/*
  文件作用：
  - 本模块只负责 AD9833 模块的最小可用控制：初始化、设置正弦频率、关闭输出。
  - 这里没有引入第三方 AD9833 库，是为了让当前 LCR 工程少一个依赖，也方便初学者直接看到：
    1) AD9833 接收 16 位串行控制字；
    2) 频率寄存器是 28 位；
    3) 写频率时要拆成两个 14 位数据字。
  - 底层使用 Arduino SPI，并把 SCLK/MOSI 映射到当前实物接线的 GPIO5/GPIO23。
  - 如果后续确认模块上的 PGA/数字电位器型号，本模块也提供一个最小 MCP41010 写入函数。
*/

void initializeAd9833Driver();
void ad9833SetSineFrequency(float frequencyHz);
void ad9833DisableOutput();
void ad9833SetPgaRaw(uint8_t value);
void printAd9833Status();
