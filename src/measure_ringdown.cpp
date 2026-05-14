#include "measure_ringdown.h"
#include <math.h>
#include "config.h"
#include "hardware_control.h"

/*
  文件作用：
  - 实现“敲钟法 / 衰减振铃法”实验。
  - 当前硬件里，持续 LC 振荡器缺少反馈闭环；但 LC 回路仍可能在受到一次短脉冲后产生衰减振铃。
  - 本实验复用 ESR 支路：GPIO17 通过 220Ω 向 TEST_X 打一个短高电平脉冲。
  - 测小电容时吸合 Lref 继电器，让 Lref=1mH 与 DUT 电容共同形成 LC 回路。
  - 脉冲结束后释放 GPIO17 为高阻，用 GPIO32 读取 LM393 输出跳变，估算振铃频率。
  - 如果抓不到足够边沿，说明当前比较器阈值、敲击能量、LC 阻尼或接线仍不足以让数字口看到振铃。
*/

constexpr uint16_t RINGDOWN_PRECHARGE_US = 250;
constexpr uint32_t RINGDOWN_CAPTURE_US = 12000;
constexpr uint8_t RINGDOWN_MAX_EDGES = 24;
constexpr uint16_t RINGDOWN_SAMPLE_DELAY_US = 2;

/*
  捕捉 GPIO32 上的边沿时间。
  输入：
  - edgeTimes：用于保存边沿发生时间的数组，单位 us，相对捕捉起点。
  - maxEdges：最多保存多少个边沿。
  输出：实际捕捉到的边沿数量。
  核心逻辑：
  - LM393 输出已经是数字信号，所以这里先用 digitalRead() 做最简单的实验验证。
  - 100nF + 1mH 理论频率约 15.9kHz，周期约 62.8us；
    2us 采样间隔足以粗略抓到边沿，但不是高精度示波器。
*/
static uint8_t captureLcInputEdges(uint32_t *edgeTimes, uint8_t maxEdges) {
  uint8_t edgeCount = 0;
  int previousLevel = digitalRead(PIN_LC_FREQ_INPUT);
  const uint32_t startUs = micros();

  while (micros() - startUs < RINGDOWN_CAPTURE_US && edgeCount < maxEdges) {
    const int level = digitalRead(PIN_LC_FREQ_INPUT);
    if (level != previousLevel) {
      edgeTimes[edgeCount] = micros() - startUs;
      edgeCount++;
      previousLevel = level;
    }
    delayMicroseconds(RINGDOWN_SAMPLE_DELAY_US);
  }

  return edgeCount;
}

/*
  根据捕捉到的边沿估算频率。
  输入：
  - edgeTimes：边沿时间数组，单位 us。
  - edgeCount：边沿数量。
  输出：频率，单位 Hz；如果边沿不足，返回 0。
  核心逻辑：
  - 相邻两个同方向边沿之间才是完整周期；但这里只知道“每次电平变化”的边沿。
  - 所以用第 1 个边沿到最后一个边沿的总时间，按“两个边沿约等于一个周期”估算频率。
  - 这只是实验估算，目的是先判断方案能不能跑通，不作为最终精度承诺。
*/
static float estimateFrequencyFromEdges(const uint32_t *edgeTimes, uint8_t edgeCount) {
  if (edgeCount < 4) {
    return 0.0f;
  }

  const uint32_t spanUs = edgeTimes[edgeCount - 1] - edgeTimes[0];
  if (spanUs == 0) {
    return 0.0f;
  }

  const float halfCycles = static_cast<float>(edgeCount - 1);
  const float cycles = halfCycles / 2.0f;
  return cycles * 1000000.0f / spanUs;
}

/*
  打印捕捉到的边沿时间，便于人工判断有没有振铃。
  输入：
  - edgeTimes：边沿时间数组。
  - edgeCount：边沿数量。
  输出：串口文本。
*/
static void printRingdownEdges(const uint32_t *edgeTimes, uint8_t edgeCount) {
  Serial.print(F("ringdown_edges | count="));
  Serial.print(edgeCount);
  Serial.print(F(" | times_us="));

  for (uint8_t i = 0; i < edgeCount; i++) {
    if (i > 0) {
      Serial.print(',');
    }
    Serial.print(edgeTimes[i]);
  }

  Serial.println();
}

/*
  小电容敲钟法实验。
  输入：无，要求 DUT 小电容接在 TEST_X 和 GND 之间。
  输出：MeasurementResult。
  核心逻辑：
  - 安全空闲。
  - 吸合 Lref 继电器，把 1mH 标准电感接到 TEST_X。
  - GPIO17 通过 220Ω 给 TEST_X 一个短高电平脉冲。
  - 释放 GPIO17 为高阻，立即捕捉 GPIO32 边沿。
  - 如果边沿足够，按 C = 1 / ((2πf)^2 Lref) 反推电容。
*/
MeasurementResult measureSmallCapacitorByRingdownExperiment() {
  Serial.println(F("ringdown_start | DUT capacitor between TEST_X and GND, Lref relay will be enabled"));

  setAllHardwareIdle();
  delay(50);
  setLrefRelay(true);
  delay(120);
  setLcFrequencyInputIdle();

  uint32_t edgeTimes[RINGDOWN_MAX_EDGES] = {};

  setEsrPulseLevel(true);
  delayMicroseconds(RINGDOWN_PRECHARGE_US);
  setEsrPulseHighZ();

  const uint8_t edgeCount = captureLcInputEdges(edgeTimes, RINGDOWN_MAX_EDGES);
  printRingdownEdges(edgeTimes, edgeCount);

  const float frequencyHz = estimateFrequencyFromEdges(edgeTimes, edgeCount);
  MeasurementResult result = makeEmptyResult(ComponentType::SmallCapacitor, edgeCount >= 4 ? "ringdown_detected" : "no_ringdown_edges");
  result.frequencyHz = frequencyHz;

  Serial.print(F("ringdown_result | edges="));
  Serial.print(edgeCount);
  Serial.print(F(" | frequency="));
  Serial.print(frequencyHz, 2);
  Serial.print(F("Hz"));

  if (frequencyHz >= LC_MIN_VALID_FREQUENCY_HZ) {
    const float omega = 2.0f * PI * frequencyHz;
    const float capacitanceFarad = 1.0f / (omega * omega * LC_LREF_HENRY);
    result.value = capacitanceFarad * 1000000000.0f;
    result.unit = "nF";
    result.status = "ok_ringdown_experiment";

    Serial.print(F(" | C="));
    Serial.print(result.value, 3);
    Serial.print(F("nF"));
  }

  Serial.println();

  setAllHardwareIdle();
  return result;
}
