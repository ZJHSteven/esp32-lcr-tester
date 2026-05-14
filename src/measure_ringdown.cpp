#include "measure_ringdown.h"
#include <math.h>
#include "adc_reader.h"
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

constexpr uint32_t RINGDOWN_CAPTURE_US = 16000;
constexpr uint32_t RINGDOWN_RELAY_CAPTURE_US = 60000;
constexpr uint8_t RINGDOWN_MAX_EDGES = 24;
constexpr uint8_t RINGDOWN_PRINT_EDGE_COUNT = 8;
constexpr uint8_t RINGDOWN_ISR_MAX_EDGES = 32;
constexpr uint16_t RINGDOWN_SAMPLE_DELAY_US = 1;

/*
  中断捕捉缓冲区。
  背景说明：
  - 前面的 captureLcInputEdges() 用 digitalRead() 轮询，已经足够抓 15.9kHz 级别的信号。
  - 但为了排除“软件轮询刚好漏掉很窄边沿”的疑问，这里再加一套 GPIO 中断捕捉。
  - volatile 表示这些变量会在中断服务函数里被异步修改，编译器不能把它们优化成普通缓存值。
*/
volatile uint8_t ringdownIsrEdgeCount = 0;
volatile uint32_t ringdownIsrStartUs = 0;
volatile uint32_t ringdownIsrEdgeTimes[RINGDOWN_ISR_MAX_EDGES] = {};

/*
  GPIO32 变化中断。
  输入/输出：无，硬件电平变化时由 ESP32 自动调用。
  核心逻辑：
  - 只记录边沿发生的相对时间，不做 Serial 打印。
  - 中断里必须极短，不能做复杂计算，否则会干扰主程序和串口。
*/
void IRAM_ATTR onRingdownLcInputChange() {
  const uint8_t index = ringdownIsrEdgeCount;
  if (index >= RINGDOWN_ISR_MAX_EDGES) {
    return;
  }
  ringdownIsrEdgeTimes[index] = micros() - ringdownIsrStartUs;
  ringdownIsrEdgeCount = index + 1;
}

struct RingdownTrial {
  const char *mode;
  uint16_t pulseUs;
  uint16_t settleAfterPulseUs;
};

struct RingdownCapture {
  uint8_t edgeCount;
  int startLevel;
  int endLevel;
  uint16_t highSamples;
  uint16_t lowSamples;
  uint16_t transitions;
  float frequencyHz;
  float capacitanceNf;
  uint16_t beforeMv;
  uint16_t chargedMv;
  uint16_t afterMv;
  uint32_t printedEdgeTimes[RINGDOWN_PRINT_EDGE_COUNT];
  bool validatedAsLcRingdown;
};

constexpr RingdownTrial RINGDOWN_TRIALS[] = {
  {"pulse_only", 50, 0},
  {"pulse_only", 100, 0},
  {"pulse_only", 250, 0},
  {"pulse_only", 500, 0},
  {"pulse_only", 1000, 0},
  {"pulse_only", 3000, 0},
  {"connected", 50, 0},
  {"connected", 100, 0},
  {"connected", 250, 0},
  {"connected", 500, 0},
  {"connected", 1000, 0},
  {"charge_then_relay", 500, 0},
  {"charge_then_relay", 1000, 0},
  {"charge_then_relay", 3000, 0},
};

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
  - 同时统计高/低样本数，这比单纯 edgeCount 更好读：
    如果 highSamples 很多、lowSamples 很少，说明比较器输出基本固定高；
    如果 lowSamples 很多、highSamples 很少，说明比较器输出基本固定低；
    如果两者都有但 edgeCount 仍低，说明可能只有一次阈值翻转，不是 LC 振铃。
*/
static RingdownCapture captureLcInputEdges(uint32_t *edgeTimes, uint8_t maxEdges, uint32_t captureWindowUs) {
  RingdownCapture capture = {};
  uint8_t edgeCount = 0;
  int previousLevel = digitalRead(PIN_LC_FREQ_INPUT);
  capture.startLevel = previousLevel;
  const uint32_t startUs = micros();

  while (micros() - startUs < captureWindowUs && edgeCount < maxEdges) {
    const int level = digitalRead(PIN_LC_FREQ_INPUT);
    if (level == HIGH) {
      capture.highSamples++;
    } else {
      capture.lowSamples++;
    }
    if (level != previousLevel) {
      edgeTimes[edgeCount] = micros() - startUs;
      if (edgeCount < RINGDOWN_PRINT_EDGE_COUNT) {
        capture.printedEdgeTimes[edgeCount] = edgeTimes[edgeCount];
      }
      edgeCount++;
      capture.transitions++;
      previousLevel = level;
    }
    delayMicroseconds(RINGDOWN_SAMPLE_DELAY_US);
  }

  capture.edgeCount = edgeCount;
  capture.endLevel = previousLevel;
  capture.frequencyHz = 0.0f;
  capture.capacitanceNf = 0.0f;
  capture.beforeMv = 0;
  capture.chargedMv = 0;
  capture.afterMv = 0;
  return capture;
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
  根据频率和 Lref 反推小电容。
  输入：
  - frequencyHz：振铃频率。
  输出：电容，单位 nF；频率无效时返回 0。
*/
static float capacitanceNfFromFrequency(float frequencyHz) {
  if (frequencyHz < LC_MIN_VALID_FREQUENCY_HZ) {
    return 0.0f;
  }
  const float omega = 2.0f * PI * frequencyHz;
  const float capacitanceFarad = 1.0f / (omega * omega * LC_LREF_HENRY);
  return capacitanceFarad * 1000000000.0f;
}

/*
  判断一组边沿能不能临时作为“可信 LC 衰减振铃”。
  输入：
  - capture：本档实验捕捉到的边沿、电平和频率摘要。
  - mode：实验模式，决定这组边沿是否有资格反推电容。
  输出：
  - true 表示可以把 frequencyHz 代入 LC 公式。
  - false 表示只能作为诊断日志，不能当成测量结果。
  为什么要这么保守：
  - `pulse_only` 不接 Lref，只能证明 GPIO17 和 LM393/GPIO32 能单次翻转。
  - `charge_then_relay` 的边沿发生在继电器闭合瞬间，实测容易混入触点弹跳和比较器毛刺。
  - 真正接近“敲钟法”的只有 `connected`：Lref 已经接入，GPIO17 敲一下后释放，再观察自由衰减。
*/
static bool isValidatedLcRingdown(const RingdownCapture &capture, const char *mode) {
  if (capture.edgeCount < 4 || capture.frequencyHz < LC_MIN_VALID_FREQUENCY_HZ) {
    return false;
  }
  return strcmp(mode, "connected") == 0;
}

/*
  打印中断捕捉到的 GPIO32 边沿时间。
  输入：
  - label：本次实验名字。
  - frequencyHz：按边沿估出来的频率。
  输出：串口单行摘要。
  解释：
  - 如果这里仍然只有 0~1 个边沿，就说明不是轮询太慢，而是 GPIO32 实际上没有振铃方波。
*/
static void printInterruptCaptureSummary(const char *label, float frequencyHz) {
  const uint8_t edgeCount = ringdownIsrEdgeCount;
  Serial.print(F("ringdown_interrupt | label="));
  Serial.print(label);
  Serial.print(F(" | edges="));
  Serial.print(edgeCount);
  Serial.print(F(" | frequency="));
  Serial.print(frequencyHz, 2);
  Serial.print(F("Hz | edge_times_us="));
  if (edgeCount == 0) {
    Serial.println(F("none"));
    return;
  }

  const uint8_t printCount = edgeCount < RINGDOWN_PRINT_EDGE_COUNT ? edgeCount : RINGDOWN_PRINT_EDGE_COUNT;
  for (uint8_t i = 0; i < printCount; i++) {
    if (i > 0) {
      Serial.print(',');
    }
    Serial.print(ringdownIsrEdgeTimes[i]);
  }
  if (edgeCount > RINGDOWN_PRINT_EDGE_COUNT) {
    Serial.print(F(",..."));
  }
  Serial.println();
}

/*
  运行“先充电，再吸合 Lref”的中断捕捉实验。
  输入：无。
  输出：串口摘要。
  核心逻辑：
  - 先把 TEST_X 放电到低电平。
  - 断开 Lref，用 GPIO17+220Ω 把 DUT 电容充到高电平。
  - 开启 GPIO32 CHANGE 中断。
  - 吸合 Lref 继电器，在继电器触点闭合和后续 80ms 内记录所有 GPIO32 边沿。
  - 如果是 100nF + 1mH 的 LC 振铃，理论周期约 63us，80ms 内应该有很多边沿；
    如果只有一次边沿，说明只是电压跨过 LM393 阈值，不是可计频振铃。
*/
static void runInterruptChargeThenRelayProbe() {
  uint32_t edgeTimesCopy[RINGDOWN_ISR_MAX_EDGES] = {};

  setAllHardwareIdle();
  delay(30);
  setDischargeMos(true);
  delay(80);
  setDischargeMos(false);
  delay(5);

  const uint16_t beforeMv = readAdcMilliVoltsFast();
  setEsrPulseLevel(true);
  delayMicroseconds(3000);
  const uint16_t chargedMv = readAdcMilliVoltsFast();
  setEsrPulseHighZ();

  noInterrupts();
  ringdownIsrEdgeCount = 0;
  ringdownIsrStartUs = micros();
  for (uint8_t i = 0; i < RINGDOWN_ISR_MAX_EDGES; i++) {
    ringdownIsrEdgeTimes[i] = 0;
  }
  interrupts();

  attachInterrupt(digitalPinToInterrupt(PIN_LC_FREQ_INPUT), onRingdownLcInputChange, CHANGE);
  setLrefRelay(true);
  delay(80);
  detachInterrupt(digitalPinToInterrupt(PIN_LC_FREQ_INPUT));

  noInterrupts();
  const uint8_t edgeCount = ringdownIsrEdgeCount;
  for (uint8_t i = 0; i < edgeCount && i < RINGDOWN_ISR_MAX_EDGES; i++) {
    edgeTimesCopy[i] = ringdownIsrEdgeTimes[i];
  }
  interrupts();

  const float frequencyHz = estimateFrequencyFromEdges(edgeTimesCopy, edgeCount);
  const uint16_t afterMv = readAdcMilliVoltsFast();

  Serial.print(F("ringdown_interrupt_setup | before_mv="));
  Serial.print(beforeMv);
  Serial.print(F(" | charged_mv="));
  Serial.print(chargedMv);
  Serial.print(F(" | after_80ms_mv="));
  Serial.println(afterMv);
  printInterruptCaptureSummary("charge_then_relay", frequencyHz);

  setAllHardwareIdle();
}

/*
  打印 Lref 接入后的慢速放电曲线。
  输入：无。
  输出：串口多行摘要。
  核心逻辑：
  - 先断开 Lref，把 DUT 电容充到高电平。
  - 再吸合 Lref，按毫秒时间点读 TEST_X 电压。
  - 这不是为了测 LC 高频，而是为了判断 Lref 路径有没有形成“能把电容能量释放掉”的真实通路。
*/
static void runLrefDischargeShapeProbe() {
  const uint16_t sampleTimesMs[] = {0, 1, 2, 5, 10, 20, 50, 100, 200};

  setAllHardwareIdle();
  delay(30);
  setDischargeMos(true);
  delay(80);
  setDischargeMos(false);
  delay(5);

  const uint16_t beforeMv = readAdcMilliVoltsFast();
  setEsrPulseLevel(true);
  delayMicroseconds(3000);
  const uint16_t chargedMv = readAdcMilliVoltsFast();
  setEsrPulseHighZ();

  Serial.print(F("ringdown_lref_shape_start | before_mv="));
  Serial.print(beforeMv);
  Serial.print(F(" | charged_mv="));
  Serial.println(chargedMv);

  const uint32_t startUs = micros();
  setLrefRelay(true);
  for (uint8_t i = 0; i < sizeof(sampleTimesMs) / sizeof(sampleTimesMs[0]); i++) {
    const uint32_t targetUs = static_cast<uint32_t>(sampleTimesMs[i]) * 1000UL;
    while (micros() - startUs < targetUs) {
      delayMicroseconds(50);
    }
    Serial.print(F("ringdown_lref_shape | t_ms="));
    Serial.print(sampleTimesMs[i]);
    Serial.print(F(" | mv="));
    Serial.println(readAdcMilliVoltsFast());
  }

  setAllHardwareIdle();
}

/*
  打印一次实验档位的摘要。
  输入：
  - trial：本次敲击参数。
  - capture：捕捉摘要。
  输出：单行串口文本。
*/
static void printRingdownTrialSummary(const RingdownTrial &trial, const RingdownCapture &capture) {
  Serial.print(F("ringdown_trial | mode="));
  Serial.print(trial.mode);
  Serial.print(F(" | pulse_us="));
  Serial.print(trial.pulseUs);
  Serial.print(F(" | settle_us="));
  Serial.print(trial.settleAfterPulseUs);
  Serial.print(F(" | start_level="));
  Serial.print(capture.startLevel);
  Serial.print(F(" | end_level="));
  Serial.print(capture.endLevel);
  Serial.print(F(" | edges="));
  Serial.print(capture.edgeCount);
  Serial.print(F(" | high_samples="));
  Serial.print(capture.highSamples);
  Serial.print(F(" | low_samples="));
  Serial.print(capture.lowSamples);
  Serial.print(F(" | transitions="));
  Serial.print(capture.transitions);
  Serial.print(F(" | mv="));
  Serial.print(capture.beforeMv);
  Serial.print('/');
  Serial.print(capture.chargedMv);
  Serial.print('/');
  Serial.print(capture.afterMv);
  Serial.print(F(" | frequency="));
  Serial.print(capture.frequencyHz, 2);
  Serial.print(F("Hz | C="));
  Serial.print(capture.capacitanceNf, 3);
  Serial.print(F("nF | edge_times_us="));
  if (capture.edgeCount == 0) {
    Serial.println(F("none"));
    return;
  }
  const uint8_t printCount = capture.edgeCount < RINGDOWN_PRINT_EDGE_COUNT ? capture.edgeCount : RINGDOWN_PRINT_EDGE_COUNT;
  for (uint8_t i = 0; i < printCount; i++) {
    if (i > 0) {
      Serial.print(',');
    }
    Serial.print(capture.printedEdgeTimes[i]);
  }
  if (capture.edgeCount > RINGDOWN_PRINT_EDGE_COUNT) {
    Serial.print(F(",..."));
  }
  Serial.println();
}

/*
  执行一次敲击档位。
  输入：
  - trial：脉冲宽度和释放后等待时间。
  输出：RingdownCapture。
  核心逻辑：
  - GPIO17 输出 HIGH，通过 220Ω 给 TEST_X 注入能量。
  - 释放为高阻。
  - 可选等待极短时间，用于避开“脉冲释放瞬间”的非振铃毛刺。
  - 捕捉 GPIO32 的数字边沿。
*/
static RingdownCapture runOneRingdownTrial(const RingdownTrial &trial) {
  uint32_t edgeTimes[RINGDOWN_MAX_EDGES] = {};
  RingdownCapture capture = {};

  setDischargeMos(true);
  delay(40);
  setDischargeMos(false);
  delay(5);

  capture.beforeMv = readAdcMilliVoltsFast();

  if (strcmp(trial.mode, "pulse_only") == 0) {
    /*
      pulse_only 是“先别谈 LC，只验证注入链路”的实验。
      - 不吸合 Lref，避免 1mH 电感直流低阻把 TEST_X 压到地。
      - GPIO17 通过 220Ω 输出 HIGH，同时立刻采 GPIO32。
      - 如果这里都看不到 TEST_X 被充高或 GPIO32 翻转，就说明 ESR 脉冲支路、
        TEST_X 夹具、LM393 输入/阈值这几项至少有一项还没跑通。
    */
    setRelaysIdle();
    delay(5);
    const uint16_t beforeMv = capture.beforeMv;
    setEsrPulseLevel(true);
    capture = captureLcInputEdges(edgeTimes, RINGDOWN_MAX_EDGES, trial.pulseUs);
    capture.beforeMv = beforeMv;
    capture.chargedMv = readAdcMilliVoltsFast();
    setEsrPulseHighZ();
    delayMicroseconds(100);
    capture.afterMv = readAdcMilliVoltsFast();
    capture.frequencyHz = estimateFrequencyFromEdges(edgeTimes, capture.edgeCount);
    capture.capacitanceNf = capacitanceNfFromFrequency(capture.frequencyHz);
    capture.validatedAsLcRingdown = isValidatedLcRingdown(capture, trial.mode);
    return capture;
  }

  if (strcmp(trial.mode, "charge_then_relay") == 0) {
    setRelaysIdle();
    delay(20);
    const uint16_t beforeMv = capture.beforeMv;

    setEsrPulseLevel(true);
    delayMicroseconds(trial.pulseUs);
    const uint16_t chargedMv = readAdcMilliVoltsFast();
    setEsrPulseHighZ();

    setLrefRelay(true);
    capture = captureLcInputEdges(edgeTimes, RINGDOWN_MAX_EDGES, RINGDOWN_RELAY_CAPTURE_US);
    capture.beforeMv = beforeMv;
    capture.chargedMv = chargedMv;
    capture.afterMv = readAdcMilliVoltsFast();
    capture.frequencyHz = estimateFrequencyFromEdges(edgeTimes, capture.edgeCount);
    capture.capacitanceNf = capacitanceNfFromFrequency(capture.frequencyHz);
    capture.validatedAsLcRingdown = isValidatedLcRingdown(capture, trial.mode);
    return capture;
  }

  setEsrPulseLevel(true);
  delayMicroseconds(trial.pulseUs);
  capture.chargedMv = readAdcMilliVoltsFast();
  setEsrPulseHighZ();

  if (trial.settleAfterPulseUs > 0) {
    delayMicroseconds(trial.settleAfterPulseUs);
  }

  RingdownCapture edgeCapture = captureLcInputEdges(edgeTimes, RINGDOWN_MAX_EDGES, RINGDOWN_CAPTURE_US);
  edgeCapture.beforeMv = capture.beforeMv;
  edgeCapture.chargedMv = capture.chargedMv;
  edgeCapture.afterMv = readAdcMilliVoltsFast();
  capture = edgeCapture;
  capture.frequencyHz = estimateFrequencyFromEdges(edgeTimes, capture.edgeCount);
  capture.capacitanceNf = capacitanceNfFromFrequency(capture.frequencyHz);
  capture.validatedAsLcRingdown = isValidatedLcRingdown(capture, trial.mode);
  return capture;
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
  Serial.println(F("ringdown_start | quiet sweep | DUT capacitor between TEST_X and GND, Lref relay enabled"));

  setAllHardwareIdle();
  delay(50);
  setLcFrequencyInputIdle();

  RingdownCapture bestCapture = {};
  RingdownTrial bestTrial = RINGDOWN_TRIALS[0];

  for (uint8_t i = 0; i < sizeof(RINGDOWN_TRIALS) / sizeof(RINGDOWN_TRIALS[0]); i++) {
    const RingdownTrial trial = RINGDOWN_TRIALS[i];
    if (strcmp(trial.mode, "connected") == 0) {
      setLrefRelay(true);
      delay(120);
    }
    const RingdownCapture capture = runOneRingdownTrial(trial);
    printRingdownTrialSummary(trial, capture);

    if (capture.validatedAsLcRingdown && !bestCapture.validatedAsLcRingdown) {
      bestCapture = capture;
      bestTrial = trial;
    } else if (capture.validatedAsLcRingdown == bestCapture.validatedAsLcRingdown && capture.edgeCount > bestCapture.edgeCount) {
      bestCapture = capture;
      bestTrial = trial;
    }

    delay(30);
  }

  runInterruptChargeThenRelayProbe();
  runLrefDischargeShapeProbe();

  MeasurementResult result = makeEmptyResult(
    ComponentType::SmallCapacitor,
    bestCapture.validatedAsLcRingdown ? "ringdown_validated" : (bestCapture.edgeCount >= 4 ? "ringdown_edges_unvalidated" : "no_ringdown_edges"));
  result.frequencyHz = bestCapture.frequencyHz;

  Serial.print(F("ringdown_best | pulse_us="));
  Serial.print(bestTrial.pulseUs);
  Serial.print(F(" | mode="));
  Serial.print(bestTrial.mode);
  Serial.print(F(" | settle_us="));
  Serial.print(bestTrial.settleAfterPulseUs);
  Serial.print(F(" | edges="));
  Serial.print(bestCapture.edgeCount);
  Serial.print(F(" | frequency="));
  Serial.print(bestCapture.frequencyHz, 2);
  Serial.print(F("Hz"));

  if (bestCapture.validatedAsLcRingdown) {
    result.value = bestCapture.capacitanceNf;
    result.unit = "nF";
    result.status = "ok_ringdown_experiment";
    Serial.print(F(" | C="));
    Serial.print(result.value, 3);
    Serial.print(F("nF"));
  } else if (bestCapture.frequencyHz >= LC_MIN_VALID_FREQUENCY_HZ) {
    Serial.print(F(" | C_untrusted="));
    Serial.print(bestCapture.capacitanceNf, 3);
    Serial.print(F("nF | verdict=unvalidated_edges_not_lc_value"));
  }

  Serial.println();

  setAllHardwareIdle();
  return result;
}
