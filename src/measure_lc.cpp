#include "measure_lc.h"
#include <math.h>
#include "ad9833_driver.h"
#include "config.h"
#include "hardware_control.h"
#include "phase_capture.h"

/*
  文件作用：
  - 实现 AD9833 扫频相位法的 LC bring-up。
  - 和旧 PCNT 计频不同，本文件不再等待“LC 自己起振”。
  - AD9833 会主动输出一个已知频率；74HC14 把 REF/SENSE 两路整形成方波；
    MCPWM Capture 计算两路上升沿时间差，得到相位。
  - 当前版本先把链路跑通和日志做清楚：只要 REF/SENSE 任一路没有边沿，就直接报出原因。
*/

enum class PhaseSweepStrategy {
  PhaseClosestToZero,
  StablePhaseClosestToZero,
  SenseLockedQuadrature,
  SenseStrongestLowPulse,
  LowestStableLock,
};

struct PhaseGpioLevelSummary {
  uint16_t refHigh;
  uint16_t refLow;
  uint16_t refTransitions;
  uint16_t senseHigh;
  uint16_t senseLow;
  uint16_t senseTransitions;
};

struct PhaseSweepPoint {
  float setFrequencyHz;
  PhaseGpioLevelSummary gpio;
  PhaseCaptureSample phase;
};

struct PhaseSweepResult {
  bool hasEnoughCapture;
  bool hasPhaseMovement;
  uint8_t validPointCount;
  float bestFrequencyHz;
  float bestPhaseAbsDeg;
  const char *status;
};

constexpr float INDUCTOR_SWEEP_HZ[] = {
  3300.0f,
  3900.0f,
  4700.0f,
  5000.0f,
  5600.0f,
  6800.0f,
  7000.0f,
  8200.0f,
  10000.0f,
  12000.0f,
  15000.0f,
  18000.0f,
  22000.0f,
  27000.0f,
  33000.0f,
  47000.0f,
  68000.0f,
  100000.0f,
  150000.0f,
  220000.0f,
};

constexpr float SMALL_CAP_SWEEP_HZ[] = {
  900000.0f,
  800000.0f,
  680000.0f,
  560000.0f,
  470000.0f,
  390000.0f,
  330000.0f,
  270000.0f,
  220000.0f,
  150000.0f,
  100000.0f,
  68000.0f,
  47000.0f,
  33000.0f,
  22000.0f,
  15000.0f,
  10000.0f,
};

constexpr float SMALL_CAP_LOW_SWEEP_HZ[] = {
  10000.0f,
  8200.0f,
  6800.0f,
  5600.0f,
  4700.0f,
  3900.0f,
  3300.0f,
  2700.0f,
  2200.0f,
};

constexpr float OPEN_BRINGUP_HZ[] = {
  1000.0f,
  5000.0f,
  PHASE_BRINGUP_TEST_HZ,
  50000.0f,
  100000.0f,
};

constexpr uint8_t PGA_BRINGUP_VALUES[] = {
  0,
  32,
  68,
  128,
  255,
};

constexpr float PHASE_INPUT_DIAG_HZ[] = {
  1000.0f,
  5000.0f,
  10000.0f,
  50000.0f,
};

/*
  用普通 digitalRead 轮询 REF/SENSE 两路数字输入。
  输入：无。
  输出：PhaseGpioLevelSummary。
  背景：
  - MCPWM Capture 是最终相位测量方案，但 bring-up 时如果 MCPWM 显示 0 个边沿，
    我们必须先判断是“硬件真的没有方波”，还是“捕获外设配置没吃到 GPIO”。
  - 这个轮询诊断不追求高精度，只看高/低样本和跳变数。哪怕频率很高，只要方波存在，
    采样窗口里通常也会看到高低样本混合或跳变。
*/
static PhaseGpioLevelSummary samplePhaseGpioLevels() {
  PhaseGpioLevelSummary summary = {};
  int previousRef = digitalRead(PIN_PHASE_REF_CAPTURE);
  int previousSense = digitalRead(PIN_PHASE_SENSE_CAPTURE);

  for (uint16_t i = 0; i < 4000; i++) {
    const int ref = digitalRead(PIN_PHASE_REF_CAPTURE);
    const int sense = digitalRead(PIN_PHASE_SENSE_CAPTURE);

    if (ref == HIGH) {
      summary.refHigh++;
    } else {
      summary.refLow++;
    }
    if (sense == HIGH) {
      summary.senseHigh++;
    } else {
      summary.senseLow++;
    }

    if (ref != previousRef) {
      summary.refTransitions++;
      previousRef = ref;
    }
    if (sense != previousSense) {
      summary.senseTransitions++;
      previousSense = sense;
    }

    delayMicroseconds(5);
  }

  return summary;
}

/*
  打印 REF/SENSE 普通 GPIO 轮询诊断。
  输入：
  - label：当前测试标签。
  - frequencyHz：AD9833 设定频率。
  - summary：轮询统计结果。
  输出：串口单行日志。
*/
static void printPhaseGpioLevelSummary(const char *label, float frequencyHz, const PhaseGpioLevelSummary &summary) {
  Serial.print(F("phase_gpio_diag | label="));
  Serial.print(label);
  Serial.print(F(" | set_f="));
  Serial.print(frequencyHz, 2);
  Serial.print(F("Hz | ref_high="));
  Serial.print(summary.refHigh);
  Serial.print(F(" | ref_low="));
  Serial.print(summary.refLow);
  Serial.print(F(" | ref_transitions="));
  Serial.print(summary.refTransitions);
  Serial.print(F(" | sense_high="));
  Serial.print(summary.senseHigh);
  Serial.print(F(" | sense_low="));
  Serial.print(summary.senseLow);
  Serial.print(F(" | sense_transitions="));
  Serial.println(summary.senseTransitions);
}

/*
  测一个数字输入脚的高/低脉宽。
  输入：
  - pin：要测试的 ESP32 GPIO。
  - highLevel：true 表示测 HIGH 脉宽，false 表示测 LOW 脉宽。
  输出：脉宽，单位微秒；如果超时没有等到该电平脉冲，返回 0。
  背景：
  - `digitalRead()` 计数可以说明采样窗口内有没有高低变化；
  - `pulseIn()` 更直观：如果 GPIO 上真有 1kHz 方波，应能看到几百微秒级高/低脉宽。
  - 这一步仍然不依赖 MCPWM Capture，用来把问题和 MCPWM 配置隔离开。
*/
static unsigned long measurePhaseInputPulse(uint8_t pin, bool highLevel) {
  constexpr unsigned long PULSE_TIMEOUT_US = 100000UL;
  return pulseIn(pin, highLevel ? HIGH : LOW, PULSE_TIMEOUT_US);
}

/*
  打印 REF/SENSE 两路在 ESP32 引脚处的直接数字诊断。
  输入：
  - frequencyHz：AD9833 当前设定频率。
  输出：串口日志。
  核心逻辑：
  - 先用普通 GPIO 轮询统计高低样本和跳变；
  - 再用 pulseIn 分别测 REF/SENSE 的高电平和低电平脉宽；
  - 如果示波器在 74HC14 输出脚有方波，但这里仍全高、脉宽为 0，
    说明 ESP32 GPIO32/GPIO35 看到的不是同一个节点，或者对应线/引脚映射有问题。
*/
static void printPhaseInputDirectDiagnostic(float frequencyHz) {
  const PhaseGpioLevelSummary levels = samplePhaseGpioLevels();
  printPhaseGpioLevelSummary("input_direct", frequencyHz, levels);

  const unsigned long refHighUs = measurePhaseInputPulse(PIN_PHASE_REF_CAPTURE, true);
  const unsigned long refLowUs = measurePhaseInputPulse(PIN_PHASE_REF_CAPTURE, false);
  const unsigned long senseHighUs = measurePhaseInputPulse(PIN_PHASE_SENSE_CAPTURE, true);
  const unsigned long senseLowUs = measurePhaseInputPulse(PIN_PHASE_SENSE_CAPTURE, false);

  Serial.print(F("phase_input_pulse | set_f="));
  Serial.print(frequencyHz, 2);
  Serial.print(F("Hz | ref_high_us="));
  Serial.print(refHighUs);
  Serial.print(F(" | ref_low_us="));
  Serial.print(refLowUs);
  Serial.print(F(" | sense_high_us="));
  Serial.print(senseHighUs);
  Serial.print(F(" | sense_low_us="));
  Serial.print(senseLowUs);
  Serial.print(F(" | ref_gpio="));
  Serial.print(PIN_PHASE_REF_CAPTURE);
  Serial.print(F(" | sense_gpio="));
  Serial.println(PIN_PHASE_SENSE_CAPTURE);
}

/*
  扫一遍模块上的 PGA/数字电位器档位。
  输入：无。
  输出：串口日志。
  目的：
  - 用户之前的 signal-gen 项目里默认电位器值是 68，但当前第一版初始化写了 255。
  - 不同 AD9833 模块的 PGA 方向可能相反：有的数值越大输出越大，有的电路会因为接法导致相反。
  - 所以 bring-up 阶段先别猜，直接扫 0/32/68/128/255，看 74HC14 输出有没有任何跳变。
*/
static void runPgaBringupSweep() {
  Serial.println(F("phase_pga_sweep_start | set AD9833 10kHz and try PGA raw values 0/32/68/128/255"));

  ad9833SetSineFrequency(PHASE_BRINGUP_TEST_HZ);
  delay(PHASE_SETTLE_MS);

  for (uint8_t i = 0; i < sizeof(PGA_BRINGUP_VALUES) / sizeof(PGA_BRINGUP_VALUES[0]); i++) {
    const uint8_t value = PGA_BRINGUP_VALUES[i];
    ad9833SetPgaRaw(value);
    delay(20);
    const PhaseGpioLevelSummary levels = samplePhaseGpioLevels();

    Serial.print(F("phase_pga_diag | pga_raw="));
    Serial.print(value);
    Serial.print(F(" | ref_high="));
    Serial.print(levels.refHigh);
    Serial.print(F(" | ref_low="));
    Serial.print(levels.refLow);
    Serial.print(F(" | ref_transitions="));
    Serial.print(levels.refTransitions);
    Serial.print(F(" | sense_high="));
    Serial.print(levels.senseHigh);
    Serial.print(F(" | sense_low="));
    Serial.print(levels.senseLow);
    Serial.print(F(" | sense_transitions="));
    Serial.println(levels.senseTransitions);
  }

  ad9833SetPgaRaw(255);
  Serial.println(F("phase_pga_sweep_done | pga_raw restored to 255"));
}

/*
  兼容旧接口：读取 REF_CAPTURE 的频率。
  输入：无。
  输出：FrequencyResult。
  背景：
  - 旧 `l/k` 代码曾通过 PCNT 统计 GPIO32 脉冲。
  - 新方案里 GPIO32 是 REF_CAPTURE，不再代表 LC 自激频率；
    这个函数只作为旧诊断接口保留，避免其他模块编译断裂。
*/
FrequencyResult measureLcFrequency() {
  ad9833SetSineFrequency(PHASE_BRINGUP_TEST_HZ);
  delay(PHASE_SETTLE_MS);
  const PhaseCaptureSample sample = samplePhaseAtFrequency(PHASE_BRINGUP_TEST_HZ, PHASE_SAMPLE_WINDOW_MS);

  FrequencyResult result;
  result.valid = sample.refOk && sample.measuredFrequencyHz >= PHASE_MIN_VALID_FREQUENCY_HZ;
  result.pulses = sample.refEvents;
  result.frequencyHz = sample.measuredFrequencyHz;
  result.status = result.valid ? "ok_ref_capture" : sample.status;
  return result;
}

/*
  打印频率测量结果。
  输入：result，频率测量结果。
  输出：串口文本。
*/
void printFrequencyResult(const FrequencyResult &result) {
  Serial.print(F("lc_frequency | pulses="));
  Serial.print(result.pulses);
  Serial.print(F(" | frequency="));
  Serial.print(result.frequencyHz, 2);
  Serial.print(F("Hz | status="));
  Serial.println(result.status);
}

/*
  在一个频点采集 REF/SENSE 相位。
  输入：
  - label：日志标签。
  - frequencyHz：AD9833 设定频率。
  输出：PhaseCaptureSample。
*/
static PhaseCaptureSample runOnePhasePoint(const char *label, float frequencyHz) {
  ad9833SetSineFrequency(frequencyHz);
  delay(PHASE_SETTLE_MS);
  const PhaseGpioLevelSummary levels = samplePhaseGpioLevels();
  printPhaseGpioLevelSummary(label, frequencyHz, levels);
  const PhaseCaptureSample sample = samplePhaseAtFrequency(frequencyHz, PHASE_SAMPLE_WINDOW_MS);
  printPhaseCaptureSample(label, sample);
  return sample;
}

/*
  根据一组扫频点做保守判定。
  输入：
  - points：扫频点数组。
  - count：点数。
  输出：PhaseSweepResult。
  核心逻辑：
  - 第一版不把“相位接近 0°”直接当谐振，因为开路直通也可能接近 0°。
  - 只有当有效点足够多，并且相位在扫频范围内出现明显变化，才认为“可能有可找的相位特征”。
  - 即便如此，当前仍输出 `phase_sweep_candidate`，而不是假装已经完成高精度 L/C 测量。
*/
static PhaseSweepResult summarizePhaseSweep(const PhaseSweepPoint *points, uint8_t count, PhaseSweepStrategy strategy) {
  PhaseSweepResult result = {};
  result.bestFrequencyHz = 0.0f;
  result.bestPhaseAbsDeg = 9999.0f;
  result.status = "no_valid_phase_points";

  float minPhase = 9999.0f;
  float maxPhase = -9999.0f;
  float bestSenseLockScore = -9999.0f;

  for (uint8_t i = 0; i < count; i++) {
    const PhaseCaptureSample sample = points[i].phase;
    if (!sample.valid) {
      continue;
    }

    result.validPointCount++;
    if (sample.phaseDeg < minPhase) {
      minPhase = sample.phaseDeg;
    }
    if (sample.phaseDeg > maxPhase) {
      maxPhase = sample.phaseDeg;
    }

    if (strategy == PhaseSweepStrategy::PhaseClosestToZero) {
      const float phaseAbs = fabs(sample.phaseDeg);
      if (phaseAbs < result.bestPhaseAbsDeg) {
        result.bestPhaseAbsDeg = phaseAbs;
        result.bestFrequencyHz = points[i].setFrequencyHz;
      }
    } else if (strategy == PhaseSweepStrategy::StablePhaseClosestToZero) {
      const PhaseGpioLevelSummary gpio = points[i].gpio;
      const float smallerEvents = static_cast<float>(sample.refEvents < sample.senseEvents ? sample.refEvents : sample.senseEvents);
      const float largerEvents = static_cast<float>(sample.refEvents > sample.senseEvents ? sample.refEvents : sample.senseEvents);
      const float lockRatio = largerEvents > 0.0f ? smallerEvents / largerEvents : 0.0f;
      const float frequencyError = sample.measuredFrequencyHz > 0.0f
        ? fabs(sample.measuredFrequencyHz - points[i].setFrequencyHz) / points[i].setFrequencyHz
        : 1.0f;
      const float phaseAbs = fabs(sample.phaseDeg);

      if (lockRatio >= 0.75f && frequencyError <= 0.35f && gpio.senseTransitions >= 20) {
        if (phaseAbs < result.bestPhaseAbsDeg) {
          result.bestPhaseAbsDeg = phaseAbs;
          result.bestFrequencyHz = points[i].setFrequencyHz;
        }
      }
    } else if (strategy == PhaseSweepStrategy::SenseLockedQuadrature) {
      const float smallerEvents = static_cast<float>(sample.refEvents < sample.senseEvents ? sample.refEvents : sample.senseEvents);
      const float largerEvents = static_cast<float>(sample.refEvents > sample.senseEvents ? sample.refEvents : sample.senseEvents);
      const float lockRatio = largerEvents > 0.0f ? smallerEvents / largerEvents : 0.0f;
      const float phaseAbs = fabs(sample.phaseDeg);
      const float quadratureError = fabs(phaseAbs - 90.0f);
      const float frequencyError = sample.measuredFrequencyHz > 0.0f
        ? fabs(sample.measuredFrequencyHz - points[i].setFrequencyHz) / points[i].setFrequencyHz
        : 1.0f;

      if (lockRatio >= 0.50f) {
        const float score = lockRatio * 200.0f - quadratureError - frequencyError * 20.0f;
        if (score > bestSenseLockScore) {
          bestSenseLockScore = score;
          result.bestPhaseAbsDeg = phaseAbs;
          result.bestFrequencyHz = points[i].setFrequencyHz;
        }
      }
    } else if (strategy == PhaseSweepStrategy::SenseStrongestLowPulse) {
      const PhaseGpioLevelSummary gpio = points[i].gpio;
      const float smallerEvents = static_cast<float>(sample.refEvents < sample.senseEvents ? sample.refEvents : sample.senseEvents);
      const float largerEvents = static_cast<float>(sample.refEvents > sample.senseEvents ? sample.refEvents : sample.senseEvents);
      const float lockRatio = largerEvents > 0.0f ? smallerEvents / largerEvents : 0.0f;
      const float frequencyError = sample.measuredFrequencyHz > 0.0f
        ? fabs(sample.measuredFrequencyHz - points[i].setFrequencyHz) / points[i].setFrequencyHz
        : 1.0f;

      if (lockRatio >= 0.75f && frequencyError <= 0.30f && gpio.senseTransitions >= 20) {
        const float score = static_cast<float>(gpio.senseLow) + lockRatio * 100.0f - frequencyError * 50.0f;
        if (score > bestSenseLockScore) {
          bestSenseLockScore = score;
          result.bestPhaseAbsDeg = fabs(sample.phaseDeg);
          result.bestFrequencyHz = points[i].setFrequencyHz;
        }
      }
    } else {
      const PhaseGpioLevelSummary gpio = points[i].gpio;
      const float smallerEvents = static_cast<float>(sample.refEvents < sample.senseEvents ? sample.refEvents : sample.senseEvents);
      const float largerEvents = static_cast<float>(sample.refEvents > sample.senseEvents ? sample.refEvents : sample.senseEvents);
      const float lockRatio = largerEvents > 0.0f ? smallerEvents / largerEvents : 0.0f;
      const float frequencyError = sample.measuredFrequencyHz > 0.0f
        ? fabs(sample.measuredFrequencyHz - points[i].setFrequencyHz) / points[i].setFrequencyHz
        : 1.0f;

      if (lockRatio >= 0.75f && frequencyError <= 0.30f && gpio.senseTransitions >= 20) {
        const float score = 1000000.0f / points[i].setFrequencyHz + lockRatio * 100.0f - frequencyError * 50.0f;
        if (score > bestSenseLockScore) {
          bestSenseLockScore = score;
          result.bestPhaseAbsDeg = fabs(sample.phaseDeg);
          result.bestFrequencyHz = points[i].setFrequencyHz;
        }
      }
    }
  }

  result.hasEnoughCapture = result.validPointCount >= 3;
  result.hasPhaseMovement = result.hasEnoughCapture && (maxPhase - minPhase >= 20.0f);

  if (!result.hasEnoughCapture) {
    result.status = "phase_capture_not_ready";
  } else if (!result.hasPhaseMovement) {
    result.status = "phase_flat_no_clear_resonance";
  } else if (strategy == PhaseSweepStrategy::StablePhaseClosestToZero && result.bestPhaseAbsDeg > 45.0f) {
    result.status = "phase_locked_but_no_clear_resonance";
  } else if (strategy == PhaseSweepStrategy::SenseStrongestLowPulse && result.bestPhaseAbsDeg > 135.0f) {
    result.status = "phase_locked_but_no_clear_resonance";
  } else if (strategy == PhaseSweepStrategy::LowestStableLock && result.bestPhaseAbsDeg > 175.0f) {
    result.status = "phase_locked_but_no_clear_resonance";
  } else {
    result.status = "phase_sweep_candidate";
  }

  return result;
}

/*
  执行一组扫频并打印摘要。
  输入：
  - label：日志标签。
  - frequencies：频率数组。
  - count：频率点数量。
  输出：PhaseSweepResult。
*/
static PhaseSweepResult runPhaseSweep(
  const char *label,
  const float *frequencies,
  uint8_t count,
  PhaseSweepStrategy strategy = PhaseSweepStrategy::PhaseClosestToZero) {
  PhaseSweepPoint points[24] = {};
  const uint8_t limitedCount = count > 24 ? 24 : count;

  for (uint8_t i = 0; i < limitedCount; i++) {
    points[i].setFrequencyHz = frequencies[i];
    ad9833SetSineFrequency(frequencies[i]);
    delay(PHASE_SETTLE_MS);
    points[i].gpio = samplePhaseGpioLevels();
    printPhaseGpioLevelSummary(label, frequencies[i], points[i].gpio);
    points[i].phase = samplePhaseAtFrequency(frequencies[i], PHASE_SAMPLE_WINDOW_MS);
    printPhaseCaptureSample(label, points[i].phase);
    if (strcmp(label, "inductor") == 0 || strcmp(label, "inductor_fine") == 0) {
      const float omega = 2.0f * PI * frequencies[i];
      const float inductanceMilliHenry = 1000.0f / (omega * omega * LC_CREF_FARAD);
      Serial.print(F("phase_candidate_l | label="));
      Serial.print(label);
      Serial.print(F(" | set_f="));
      Serial.print(frequencies[i], 2);
      Serial.print(F("Hz | L_from_set="));
      Serial.print(inductanceMilliHenry, 6);
      Serial.println(F("mH"));
    }
  }

  const PhaseSweepResult result = summarizePhaseSweep(points, limitedCount, strategy);

  Serial.print(F("phase_sweep_summary | label="));
  Serial.print(label);
  Serial.print(F(" | valid_points="));
  Serial.print(result.validPointCount);
  Serial.print(F(" | best_f="));
  Serial.print(result.bestFrequencyHz, 2);
  Serial.print(F("Hz | best_abs_phase="));
  Serial.print(result.bestPhaseAbsDeg, 2);
  Serial.print(F("deg | status="));
  Serial.println(result.status);

  return result;
}

/*
  围绕粗扫候选频点做一轮线性细扫。
  输入：
  - label：日志标签。
  - centerHz：粗扫找到的候选频率。
  输出：细扫摘要。
  核心逻辑：
  - 当前硬件还在 bring-up，真实可翻转频段可能和理论谐振点相差很大。
  - 先用粗扫找“至少能被 REF/SENSE 捕获的频段”，再围绕这个频段加密点位；
    这样比从 10k 一路扫到 800k 更容易看清边沿在哪一段出现/消失。
*/
static PhaseSweepResult runFineSweepAround(const char *label, float centerHz, PhaseSweepStrategy strategy = PhaseSweepStrategy::PhaseClosestToZero) {
  float fineFrequencies[9] = {};
  float startHz = centerHz * 0.75f;
  float stepHz = centerHz * 0.0625f;

  if (startHz < 1000.0f) {
    startHz = 1000.0f;
  }
  if (stepHz < 250.0f) {
    stepHz = 250.0f;
  }

  for (uint8_t i = 0; i < 9; i++) {
    fineFrequencies[i] = startHz + stepHz * static_cast<float>(i);
  }

  Serial.print(F("phase_fine_sweep_start | label="));
  Serial.print(label);
  Serial.print(F(" | center_f="));
  Serial.print(centerHz, 2);
  Serial.println(F("Hz"));

  return runPhaseSweep(label, fineFrequencies, 9, strategy);
}

/*
  开路相位链路 bring-up。
  输入：无。
  输出：串口日志。
  操作要求：
  - TEST_X 当前先不接 DUT。
  - 不吸合 Cref/Lref 继电器。
  - AD9833 PGA_OUT 仍通过 10k 注入 TEST_X，所以理论上 REF 和 SENSE 都应能看到方波；
    REF 有、SENSE 没有，优先查 TEST_X 注入电阻、SENSE 交流耦合/偏置、74HC14 Pin3/Pin4 和 GPIO35。
*/
void runPhaseOpenCircuitBringup() {
  Serial.println();
  Serial.println(F("=== AD9833 + 74HC14 + MCPWM phase open-circuit bring-up ==="));
  Serial.println(F("Keep DUT empty. Relays stay idle. Expect REF capture first; SENSE should also toggle if PGA_OUT reaches TEST_X through Rdrive."));

  setAllHardwareIdle();
  printAd9833Status();
  runPgaBringupSweep();

  const PhaseSweepResult result = runPhaseSweep(
    "open",
    OPEN_BRINGUP_HZ,
    sizeof(OPEN_BRINGUP_HZ) / sizeof(OPEN_BRINGUP_HZ[0]));

  if (strcmp(result.status, "phase_capture_not_ready") == 0) {
    Serial.println(F("phase_open_hint=check AD9833 output, PGA amplitude, 74HC14 power/bias, GPIO32/GPIO35 wiring"));
  } else {
    Serial.println(F("phase_open_done | if both channels are ok, next step is direct-through calibration then load sweep"));
  }

  ad9833DisableOutput();
  setAllHardwareIdle();
  Serial.println();
}

/*
  REF/SENSE 数字输入链路诊断。
  输入：无。
  输出：串口日志。
  操作要求：
  - 用示波器同时确认 74HC14 的 REF_OUT/SENSE_OUT 是否真的接到 ESP32 GPIO32/GPIO35。
  - 本命令不吸合 Lref/Cref，不做 LC 计算，只让 AD9833 输出几个固定频率。
  - 如果本命令在 1kHz 也读不到跳变，就不要继续调扫频算法，应先核对 GPIO 线。
*/
void runPhaseDigitalInputDiagnostic() {
  Serial.println();
  Serial.println(F("=== REF/SENSE direct ESP32 GPIO diagnostic ==="));
  Serial.println(F("No relay. PGA raw=255. Check GPIO32 REF and GPIO35 SENSE with digitalRead + pulseIn."));

  setAllHardwareIdle();
  pinMode(PIN_PHASE_REF_CAPTURE, INPUT);
  pinMode(PIN_PHASE_SENSE_CAPTURE, INPUT);
  ad9833SetPgaRaw(255);

  for (uint8_t i = 0; i < sizeof(PHASE_INPUT_DIAG_HZ) / sizeof(PHASE_INPUT_DIAG_HZ[0]); i++) {
    const float frequencyHz = PHASE_INPUT_DIAG_HZ[i];
    ad9833SetSineFrequency(frequencyHz);
    delay(30);
    printPhaseInputDirectDiagnostic(frequencyHz);
  }

  const PhaseCaptureSample sample = samplePhaseAtFrequency(1000.0f, 200);
  printPhaseCaptureSample("input_direct_mcpwm_1k", sample);

  ad9833DisableOutput();
  setAllHardwareIdle();
  Serial.println();
}

/*
  Lref 接入状态下的 REF/SENSE 输入诊断。
  输入：无。
  输出：串口日志。
  用途：
  - `3` 命令证明“不吸合继电器时”GPIO32/GPIO35 能看到方波。
  - `k` 命令会吸合 Lref，TEST_X 的阻抗和 SENSE 前端都会变化；
    如果一吸合 Lref 后两路变成全高/全低，就不是扫频算法能直接解决的。
  - 本命令只吸合 Lref 并扫固定频率，不计算电容值，方便示波器同步看 REF_OUT/SENSE_OUT。
*/
void runPhaseLrefInputDiagnostic() {
  Serial.println();
  Serial.println(F("=== Lref relay REF/SENSE GPIO diagnostic ==="));
  Serial.println(F("Lref relay active. PGA raw=255. This isolates relay-loaded input behavior before running k."));

  setAllHardwareIdle();
  setLrefRelay(true);
  delay(120);
  pinMode(PIN_PHASE_REF_CAPTURE, INPUT);
  pinMode(PIN_PHASE_SENSE_CAPTURE, INPUT);
  ad9833SetPgaRaw(255);

  const float diagnosticHz[] = {
    10000.0f,
    15000.0f,
    22000.0f,
    47000.0f,
    100000.0f,
    330000.0f,
    680000.0f,
    800000.0f,
  };

  for (uint8_t i = 0; i < sizeof(diagnosticHz) / sizeof(diagnosticHz[0]); i++) {
    const float frequencyHz = diagnosticHz[i];
    ad9833SetSineFrequency(frequencyHz);
    delay(30);
    printPhaseInputDirectDiagnostic(frequencyHz);
  }

  ad9833DisableOutput();
  setRelaysIdle();
  Serial.println();
}

/*
  测电感：AD9833 扫频 + Cref 标准电容。
  输入：无。
  输出：MeasurementResult。
  核心逻辑：
  - 吸合 Cref 继电器，让 DUT 电感与 100nF 标准电容形成被扫频的 LC 网络。
  - 扫 5kHz~220kHz，覆盖 10mH~10uH 与 100nF 的理论谐振范围。
  - 第一版只在相位特征明显时输出候选值，否则返回明确状态。
*/
MeasurementResult measureInductorWithCref() {
  Serial.println(F("lc_phase_inductor_start | AD9833 sweep with Cref relay"));

  setAllHardwareIdle();
  setCrefRelay(true);
  delay(120);

  const PhaseSweepResult sweep = runPhaseSweep(
    "inductor",
    INDUCTOR_SWEEP_HZ,
    sizeof(INDUCTOR_SWEEP_HZ) / sizeof(INDUCTOR_SWEEP_HZ[0]),
    PhaseSweepStrategy::StablePhaseClosestToZero);

  MeasurementResult result = makeEmptyResult(ComponentType::Inductor, sweep.status);
  result.frequencyHz = sweep.bestFrequencyHz;

  if (strcmp(sweep.status, "phase_sweep_candidate") == 0 && sweep.bestFrequencyHz >= PHASE_MIN_VALID_FREQUENCY_HZ) {
    const float omega = 2.0f * PI * sweep.bestFrequencyHz;
    const float inductanceHenry = 1.0f / (omega * omega * LC_CREF_FARAD);
    result.value = inductanceHenry * 1000.0f;
    result.unit = "mH";
    result.status = "phase_candidate_needs_calibration";
  }

  ad9833DisableOutput();
  setRelaysIdle();
  return result;
}

/*
  测小电容：AD9833 扫频 + Lref 标准电感。
  输入：无。
  输出：MeasurementResult。
  核心逻辑：
  - 吸合 Lref 继电器，让 DUT 小电容与 1mH 标准电感形成被扫频的 LC 网络。
  - 扫 10kHz~800kHz，覆盖 100nF~约 40pF 的主要发挥范围。
  - 当前仍是 bring-up/候选结果，必须后续用已知电容实测校准后再收紧为正式测量。
*/
MeasurementResult measureSmallCapacitorWithLref() {
  Serial.println(F("lc_phase_small_cap_start | AD9833 sweep with Lref relay"));

  setAllHardwareIdle();
  setLrefRelay(true);
  delay(120);

  const PhaseSweepResult coarseSweep = runPhaseSweep(
    "small_cap",
    SMALL_CAP_SWEEP_HZ,
    sizeof(SMALL_CAP_SWEEP_HZ) / sizeof(SMALL_CAP_SWEEP_HZ[0]),
    PhaseSweepStrategy::SenseStrongestLowPulse);

  PhaseSweepResult sweep = coarseSweep;

  if (coarseSweep.validPointCount > 0 && coarseSweep.bestFrequencyHz >= PHASE_MIN_VALID_FREQUENCY_HZ) {
    sweep = runFineSweepAround("small_cap_fine", coarseSweep.bestFrequencyHz, PhaseSweepStrategy::SenseStrongestLowPulse);
  } else {
    const PhaseSweepResult lowSweep = runPhaseSweep(
      "small_cap_low",
      SMALL_CAP_LOW_SWEEP_HZ,
      sizeof(SMALL_CAP_LOW_SWEEP_HZ) / sizeof(SMALL_CAP_LOW_SWEEP_HZ[0]));
    if (lowSweep.validPointCount > sweep.validPointCount) {
      sweep = lowSweep;
    }
  }

  MeasurementResult result = makeEmptyResult(ComponentType::SmallCapacitor, sweep.status);
  result.frequencyHz = sweep.bestFrequencyHz;

  if (strcmp(sweep.status, "phase_sweep_candidate") == 0 && sweep.bestFrequencyHz >= PHASE_MIN_VALID_FREQUENCY_HZ) {
    const float omega = 2.0f * PI * sweep.bestFrequencyHz;
    const float capacitanceFarad = 1.0f / (omega * omega * LC_LREF_HENRY);
    result.value = capacitanceFarad * 1000000000.0f;
    result.unit = "nF";
    result.status = "phase_candidate_needs_calibration";
  }

  ad9833DisableOutput();
  setRelaysIdle();
  return result;
}
