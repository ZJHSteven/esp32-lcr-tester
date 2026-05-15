#include "phase_capture.h"
#include <driver/mcpwm.h>
#include "config.h"

/*
  文件作用：
  - 使用当前 PlatformIO / Arduino-ESP32 2.x 自带的 ESP-IDF 4.x 旧 MCPWM Capture API。
  - 这个版本没有 mcpwm_cap.h / mcpwm_prelude.h 的新对象式 API，
    但旧 API 仍然可以把 CAP0/CAP1 两个输入接到同一个 MCPWM capture timer。
  - 经典 ESP32 的 capture timer 文档说明使用 APB 时钟，常见为 80MHz。
*/

struct CaptureChannelState {
  volatile uint32_t previousTick;
  volatile uint32_t latestTick;
  volatile uint32_t eventCount;
};

static CaptureChannelState refState = {0, 0, 0};
static CaptureChannelState senseState = {0, 0, 0};
static portMUX_TYPE phaseCaptureMux = portMUX_INITIALIZER_UNLOCKED;
static bool phaseCaptureInitialized = false;

/*
  读取两个捕获 GPIO 的普通轮询相位。
  输入：
  - expectedFrequencyHz：AD9833 设定频率，仅用于日志和采样窗口约束。
  - sampleWindowMs：采样窗口长度。
  输出：PhaseCaptureSample。
  背景：
  - MCPWM Capture 是最终目标，但当前台架已经证明 digitalRead 能看到 REF/SENSE 翻转，
    而 MCPWM 回调仍可能因为旧 API、GPIO matrix 或 Arduino pinMode 交互收不到事件。
  - 为了不中断硬件调试，本函数提供一个保守 fallback：用 micros() 给普通 GPIO 上升沿打时间戳。
  - 轮询法不适合几百 kHz 以上的精密相位；但对 100nF + 1mH 理论约 15.9kHz 的 bring-up 足够有用。
*/
static PhaseCaptureSample samplePhaseByPolling(float expectedFrequencyHz, uint16_t sampleWindowMs) {
  PhaseCaptureSample sample = {};
  sample.expectedFrequencyHz = expectedFrequencyHz;
  sample.measuredFrequencyHz = 0.0f;
  sample.phaseDeg = 0.0f;
  sample.refPeriodTicks = 0.0f;
  sample.phaseTicks = 0;
  sample.status = "polling_no_ref_no_sense";

  uint32_t refPreviousUs = 0;
  uint32_t refLatestUs = 0;
  uint32_t senseLatestUs = 0;
  uint32_t refEvents = 0;
  uint32_t senseEvents = 0;

  int previousRef = digitalRead(PIN_PHASE_REF_CAPTURE);
  int previousSense = digitalRead(PIN_PHASE_SENSE_CAPTURE);
  const uint32_t startUs = micros();
  const uint32_t windowUs = static_cast<uint32_t>(sampleWindowMs) * 1000UL;

  while (static_cast<uint32_t>(micros() - startUs) < windowUs) {
    const uint32_t nowUs = micros();
    const int ref = digitalRead(PIN_PHASE_REF_CAPTURE);
    const int sense = digitalRead(PIN_PHASE_SENSE_CAPTURE);

    if (previousRef == LOW && ref == HIGH) {
      refPreviousUs = refLatestUs;
      refLatestUs = nowUs;
      refEvents++;
    }

    if (previousSense == LOW && sense == HIGH) {
      senseLatestUs = nowUs;
      senseEvents++;
    }

    previousRef = ref;
    previousSense = sense;
  }

  sample.refEvents = refEvents;
  sample.senseEvents = senseEvents;
  sample.refOk = refEvents >= PHASE_MIN_CAPTURE_EVENTS;
  sample.senseOk = senseEvents >= PHASE_MIN_CAPTURE_EVENTS;

  if (!sample.refOk && !sample.senseOk) {
    sample.status = "polling_no_ref_no_sense";
    return sample;
  }
  if (!sample.refOk) {
    sample.status = "polling_no_ref_capture";
    return sample;
  }
  if (!sample.senseOk) {
    sample.status = "polling_no_sense_capture";
    return sample;
  }
  if (refPreviousUs == 0 || refLatestUs <= refPreviousUs) {
    sample.status = "polling_ref_interval_zero";
    return sample;
  }

  const uint32_t periodUs = refLatestUs - refPreviousUs;
  if (periodUs == 0) {
    sample.status = "polling_ref_interval_zero";
    return sample;
  }

  int32_t dtUs = static_cast<int32_t>(senseLatestUs - refLatestUs);
  const int32_t roundedPeriodUs = static_cast<int32_t>(periodUs);
  dtUs %= roundedPeriodUs;
  if (dtUs < 0) {
    dtUs += roundedPeriodUs;
  }
  if (dtUs > roundedPeriodUs / 2) {
    dtUs -= roundedPeriodUs;
  }

  sample.valid = true;
  sample.status = "ok_polling";
  sample.refPeriodTicks = static_cast<float>(periodUs);
  sample.phaseTicks = dtUs;
  sample.measuredFrequencyHz = 1000000.0f / static_cast<float>(periodUs);
  sample.phaseDeg = 360.0f * static_cast<float>(dtUs) / static_cast<float>(roundedPeriodUs);

  if (sample.measuredFrequencyHz < PHASE_MIN_VALID_FREQUENCY_HZ) {
    sample.valid = false;
    sample.status = "polling_frequency_too_low";
  }

  return sample;
}

/*
  MCPWM 捕获回调。
  输入：
  - capChannel：触发的捕获通道。
  - edata：ESP-IDF 提供的捕获数据，里面包含 cap_value 时间戳。
  输出：
  - false：不唤醒高优先级任务。
  核心逻辑：
  - 回调运行在中断环境，绝对不能 Serial.print、delay 或做复杂计算。
  - 这里只把最近两次时间戳和事件计数保存下来，主循环稍后再计算相位。
*/
static bool IRAM_ATTR onMcpwmCapture(
  mcpwm_unit_t,
  mcpwm_capture_channel_id_t capChannel,
  const cap_event_data_t *edata,
  void *) {
  CaptureChannelState *state = nullptr;
  if (capChannel == MCPWM_SELECT_CAP0) {
    state = &refState;
  } else if (capChannel == MCPWM_SELECT_CAP1) {
    state = &senseState;
  } else {
    return false;
  }

  portENTER_CRITICAL_ISR(&phaseCaptureMux);
  state->previousTick = state->latestTick;
  state->latestTick = edata->cap_value;
  state->eventCount++;
  portEXIT_CRITICAL_ISR(&phaseCaptureMux);
  return false;
}

/*
  初始化一个 MCPWM 捕获通道。
  输入：
  - signal：MCPWM_CAP_0 / MCPWM_CAP_1 这种 GPIO 矩阵信号。
  - channel：MCPWM_SELECT_CAP0 / MCPWM_SELECT_CAP1 这种捕获通道编号。
  - gpio：实际 ESP32 GPIO。
  输出：无。
*/
static void setupOneCaptureChannel(mcpwm_io_signals_t signal, mcpwm_capture_channel_id_t channel, uint8_t gpio) {
  pinMode(gpio, INPUT);
  mcpwm_gpio_init(MCPWM_UNIT_0, signal, gpio);

  mcpwm_capture_config_t config = {};
  config.cap_edge = MCPWM_POS_EDGE;
  config.cap_prescale = PHASE_CAPTURE_PRESCALE;
  config.capture_cb = onMcpwmCapture;
  config.user_data = nullptr;
  mcpwm_capture_enable_channel(MCPWM_UNIT_0, channel, &config);
}

/*
  重新把 REF/SENSE 两个 GPIO 绑定到 MCPWM Capture。
  输入：无。
  输出：无。
  背景：
  - 本工程的 setAllHardwareIdle() 会为了安全把很多引脚重新切回 INPUT。
  - Arduino 的 pinMode() 可能覆盖 ESP32 GPIO matrix 里 MCPWM Capture 的输入绑定。
  - 如果只在 setup() 初始化一次 MCPWM，后续 digitalRead() 能看到方波，但 MCPWM 可能收不到边沿。
  - 因此每次正式采样前都先 disable + enable 两个捕获通道，相当于给捕获外设重新“插线”。
*/
void reattachPhaseCaptureInputs() {
  mcpwm_capture_disable_channel(MCPWM_UNIT_0, MCPWM_SELECT_CAP0);
  mcpwm_capture_disable_channel(MCPWM_UNIT_0, MCPWM_SELECT_CAP1);
  setupOneCaptureChannel(MCPWM_CAP_0, MCPWM_SELECT_CAP0, PIN_PHASE_REF_CAPTURE);
  setupOneCaptureChannel(MCPWM_CAP_1, MCPWM_SELECT_CAP1, PIN_PHASE_SENSE_CAPTURE);
}

/*
  初始化 MCPWM Capture 双通道。
  输入：无。
  输出：无。
  核心逻辑：
  - CAP0 接 REF_CAPTURE，也就是 74HC14 Pin2 -> GPIO32。
  - CAP1 接 SENSE_CAPTURE，也就是 74HC14 Pin4 -> GPIO35。
  - 两路只抓上升沿，且使用同一个 MCPWM_UNIT_0 capture timer。
*/
void initializePhaseCapture() {
  if (phaseCaptureInitialized) {
    reattachPhaseCaptureInputs();
    return;
  }

  reattachPhaseCaptureInputs();
  resetPhaseCaptureCounters();
  phaseCaptureInitialized = true;
}

/*
  清空捕获计数器快照。
  输入：无。
  输出：无。
  目的：
  - 每个频点开始采样前都清零，这样 refEvents/senseEvents 能反映当前频点有没有方波。
*/
void resetPhaseCaptureCounters() {
  portENTER_CRITICAL(&phaseCaptureMux);
  refState.previousTick = 0;
  refState.latestTick = 0;
  refState.eventCount = 0;
  senseState.previousTick = 0;
  senseState.latestTick = 0;
  senseState.eventCount = 0;
  portEXIT_CRITICAL(&phaseCaptureMux);
}

/*
  对一个频点采样并计算相位。
  输入：
  - expectedFrequencyHz：AD9833 设定频率，仅用于日志对照。
  - sampleWindowMs：采样窗口长度。
  输出：PhaseCaptureSample。
  核心逻辑：
  - 等待一段窗口，让 ISR 收到若干 REF/SENSE 上升沿。
  - REF 相邻两次捕获间隔 = N 个周期，因此单周期 tick = refInterval / N。
  - SENSE 最新时间戳减 REF 最新时间戳，再折叠到一个周期内，就是相位时间差。
*/
PhaseCaptureSample samplePhaseAtFrequency(float expectedFrequencyHz, uint16_t sampleWindowMs) {
  initializePhaseCapture();
  reattachPhaseCaptureInputs();
  resetPhaseCaptureCounters();
  delay(sampleWindowMs);

  uint32_t refPrevious = 0;
  uint32_t refLatest = 0;
  uint32_t refEvents = 0;
  uint32_t senseLatest = 0;
  uint32_t senseEvents = 0;

  portENTER_CRITICAL(&phaseCaptureMux);
  refPrevious = refState.previousTick;
  refLatest = refState.latestTick;
  refEvents = refState.eventCount;
  senseLatest = senseState.latestTick;
  senseEvents = senseState.eventCount;
  portEXIT_CRITICAL(&phaseCaptureMux);

  PhaseCaptureSample sample = {};
  sample.expectedFrequencyHz = expectedFrequencyHz;
  sample.refEvents = refEvents;
  sample.senseEvents = senseEvents;
  sample.refOk = refEvents >= PHASE_MIN_CAPTURE_EVENTS;
  sample.senseOk = senseEvents >= PHASE_MIN_CAPTURE_EVENTS;
  sample.measuredFrequencyHz = 0.0f;
  sample.phaseDeg = 0.0f;
  sample.refPeriodTicks = 0.0f;
  sample.phaseTicks = 0;

  if (!sample.refOk && !sample.senseOk) {
    const PhaseCaptureSample fallback = samplePhaseByPolling(expectedFrequencyHz, sampleWindowMs);
    if (fallback.valid || fallback.refOk || fallback.senseOk) {
      return fallback;
    }
    sample.status = "no_ref_no_sense";
    return sample;
  }
  if (!sample.refOk) {
    const PhaseCaptureSample fallback = samplePhaseByPolling(expectedFrequencyHz, sampleWindowMs);
    if (fallback.valid || fallback.refOk || fallback.senseOk) {
      return fallback;
    }
    sample.status = "no_ref_capture";
    return sample;
  }
  if (!sample.senseOk) {
    const PhaseCaptureSample fallback = samplePhaseByPolling(expectedFrequencyHz, sampleWindowMs);
    if (fallback.valid || fallback.refOk || fallback.senseOk) {
      return fallback;
    }
    sample.status = "no_sense_capture";
    return sample;
  }

  const uint32_t refIntervalTicks = refLatest - refPrevious;
  if (refIntervalTicks == 0) {
    sample.status = "ref_interval_zero";
    return sample;
  }

  const float periodTicks = static_cast<float>(refIntervalTicks) / static_cast<float>(PHASE_CAPTURE_PRESCALE);
  if (periodTicks < 1.0f) {
    sample.status = "period_too_short";
    return sample;
  }

  const int32_t roundedPeriodTicks = static_cast<int32_t>(periodTicks + 0.5f);
  if (roundedPeriodTicks <= 0) {
    sample.status = "period_rounding_failed";
    return sample;
  }

  int32_t dtTicks = static_cast<int32_t>(senseLatest - refLatest);
  dtTicks %= roundedPeriodTicks;
  if (dtTicks < 0) {
    dtTicks += roundedPeriodTicks;
  }
  if (dtTicks > roundedPeriodTicks / 2) {
    dtTicks -= roundedPeriodTicks;
  }

  sample.valid = true;
  sample.status = "ok";
  sample.refPeriodTicks = periodTicks;
  sample.phaseTicks = dtTicks;
  sample.measuredFrequencyHz = PHASE_CAPTURE_CLOCK_HZ / periodTicks;
  sample.phaseDeg = 360.0f * static_cast<float>(dtTicks) / static_cast<float>(roundedPeriodTicks);

  if (sample.measuredFrequencyHz < PHASE_MIN_VALID_FREQUENCY_HZ) {
    sample.valid = false;
    sample.status = "frequency_too_low";
  }

  return sample;
}

/*
  打印相位采样结果。
  输入：
  - label：当前测试阶段，例如 open、L_sweep、C_sweep。
  - sample：采样结果。
  输出：串口单行日志。
*/
void printPhaseCaptureSample(const char *label, const PhaseCaptureSample &sample) {
  Serial.print(F("phase_capture | label="));
  Serial.print(label);
  Serial.print(F(" | set_f="));
  Serial.print(sample.expectedFrequencyHz, 2);
  Serial.print(F("Hz | measured_f="));
  Serial.print(sample.measuredFrequencyHz, 2);
  Serial.print(F("Hz | phase="));
  Serial.print(sample.phaseDeg, 2);
  Serial.print(F("deg | ref_events="));
  Serial.print(sample.refEvents);
  Serial.print(F(" | sense_events="));
  Serial.print(sample.senseEvents);
  Serial.print(F(" | period_ticks="));
  Serial.print(sample.refPeriodTicks, 2);
  Serial.print(F(" | phase_ticks="));
  Serial.print(sample.phaseTicks);
  Serial.print(F(" | status="));
  Serial.println(sample.status);
}
