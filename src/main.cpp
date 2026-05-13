#include <Arduino.h>

/*
  文件作用：
  - 这是“回到原计划”的第一天/第二天过渡测试固件。
  - 它不再使用 ESP32 DAC，而是完全按最终方案使用“GPIO 输出 3.3V / GPIO 高阻态”
    来切换参考电阻支路。
  - 当前支持两个已经能在面包板上验证的能力：
    1) 电阻分档测量：GPIO14 通过 1kΩ 参考电阻测 100Ω～2kΩ；
       GPIO27 通过 10kΩ 参考电阻测 2kΩ～10kΩ。
    2) 大电容 RC 充电测量：GPIO26 通过 100kΩ 参考电阻给电容充电，
       用户先手动放电，再由程序记录充到 63.2% 目标电压所需时间。

  当前最终方案引脚：
  - GPIO25 ── 1MΩ   ── TEST_X：轻探测 / 后续高阻或振荡相关预留
  - GPIO26 ── 100kΩ ── TEST_X：大电容 RC 充电 / 高阻探测
  - GPIO27 ── 10kΩ  ── TEST_X：2kΩ～10kΩ 电阻主档
  - GPIO14 ── 1kΩ   ── TEST_X：100Ω～2kΩ 低阻档
  - GPIO34 ────────── TEST_X：ADC1 输入，只负责读电压
  - 被测元件 DUT 一端接 TEST_X，另一端接 GND

  串口命令：
  - h：打印帮助。
  - 1：只测 1kΩ 参考档，适合你现在手动接 220Ω、1kΩ、1.8kΩ。
  - 0：只测 10kΩ 参考档，适合 2kΩ～10kΩ。
  - a：自动电阻测量。先看 1kΩ 档，低于约 2kΩ 就采用 1kΩ 档；
       否则再切到 10kΩ 档。
  - p：暂停默认每秒自动电阻测量。测电容前建议先暂停，否则程序会周期性给 TEST_X 加电。
  - r：恢复默认每秒自动电阻测量。
  - c：大电容 RC 充电测量。发送前请先把电容手动放电到接近 0V。
*/

// =========================
// 一、硬件引脚与参考值配置
// =========================

// GPIO34 是 ESP32 ADC1 输入脚；它只能输入，正适合固定监听 TEST_X。
constexpr uint8_t PIN_ADC_TEST_X = 34;

// 四个参考电阻支路，按最终方案固定到不同 GPIO。
constexpr uint8_t PIN_R_1M = 25;
constexpr uint8_t PIN_R_100K = 26;
constexpr uint8_t PIN_R_10K = 27;
constexpr uint8_t PIN_R_1K = 14;

// 当前面包板和最终方案使用的参考电阻标称值；后续拿万用表量到实测值后，应改成实测值。
constexpr float R_1M_OHM = 1000000.0f;
constexpr float R_100K_OHM = 100000.0f;
constexpr float R_10K_OHM = 10000.0f;
constexpr float R_1K_OHM = 1000.0f;

// GPIO 输出 HIGH 时理论接近 3.3V；第一版先用 3300mV，后续可做 VCC 校准。
constexpr float GPIO_HIGH_MV = 3300.0f;

// ESP32 Arduino 当前用 12 位 ADC；0~4095 raw 用来做 debug，不直接当精密电压。
constexpr float ADC_RAW_FULL_SCALE = 4095.0f;

// 多次采样取平均，降低面包板接触、电源纹波和 ADC 抖动带来的随机误差。
constexpr uint16_t SAMPLE_COUNT = 128;

// 普通电阻测量每次采样间隔 2ms，兼顾稳定性和串口刷新速度。
constexpr uint16_t SAMPLE_DELAY_MS = 2;

// 切换参考支路后等待节点稳定；纯电阻分压一般很快，但面包板/ADC 输入仍留一点余量。
constexpr uint16_t RANGE_SETTLE_MS = 80;

// 11dB 衰减下 ESP32 低端 150mV 以下不适合当精密结果；低于此值提示需要更低 Rref。
constexpr float ADC_LOW_CONFIDENCE_MV = 150.0f;

// 接近高电平时分母太小，按开路或超量程处理。
constexpr float OPEN_RATIO = 0.98f;

// 自动分档阈值：100Ω～2kΩ 采用 1k 档，2kΩ～10kΩ 采用 10k 档。
constexpr float AUTO_RANGE_SPLIT_OHM = 2000.0f;

// RC 充电测量目标：到达最终电压的 63.2% 时，t ≈ R * C。
constexpr float RC_TARGET_RATIO = 0.632f;

// 100kΩ 充 100μF 的时间常数约 10s；这里给 35s 超时，够第一版手测。
constexpr uint32_t RC_TIMEOUT_US = 35000000UL;

// 启动 RC 测量前，TEST_X 必须已经被手动放电到这个电压以下。
constexpr float RC_DISCHARGED_LIMIT_MV = 120.0f;

/*
  RefRange 描述一个参考电阻档位。
  - name：串口显示用名字。
  - pin：这个档位对应的 ESP32 GPIO。
  - resistanceOhm：这个档位串联的参考电阻值。
  - intendedUse：这个档位的用途说明，便于初学者对照接线。
*/
struct RefRange {
  const char *name;
  uint8_t pin;
  float resistanceOhm;
  const char *intendedUse;
};

// 四个最终方案档位，今天主要用 R1K/R10K/R100K。
constexpr RefRange RANGE_1M = {"R1M", PIN_R_1M, R_1M_OHM, "high impedance probe / future use"};
constexpr RefRange RANGE_100K = {"R100K", PIN_R_100K, R_100K_OHM, "large capacitor RC charge"};
constexpr RefRange RANGE_10K = {"R10K", PIN_R_10K, R_10K_OHM, "2k-10k resistor range"};
constexpr RefRange RANGE_1K = {"R1K", PIN_R_1K, R_1K_OHM, "100-2k resistor range"};

// 统一保存所有可切换参考支路，方便“一键全部高阻”。
constexpr uint8_t REF_PINS[] = {PIN_R_1M, PIN_R_100K, PIN_R_10K, PIN_R_1K};

// 默认自动打印电阻测量结果，方便手头换电阻时不用每次敲命令；测电容前要暂停。
bool autoResistancePrintEnabled = true;

/*
  AdcSample 保存一次平均后的 ADC 采样结果。
  - raw：原始 ADC 码值，适合观察底层是否接近 0 或饱和。
  - milliVolts：Arduino-ESP32 校准后的毫伏值，当前用于计算。
  - linearMilliVolts：按 raw 线性换算出来的毫伏值，只做 debug 对照。
*/
struct AdcSample {
  uint16_t raw;
  uint16_t milliVolts;
  float linearMilliVolts;
};

/*
  ResistanceResult 保存一次电阻测量的完整结果。
  - valid：公式是否有效。
  - warning：对低压、开路、超量程等边界情况的中文/英文短提示。
*/
struct ResistanceResult {
  RefRange range;
  AdcSample sample;
  float resistanceOhm;
  float ratio;
  bool valid;
  const char *warning;
};

// =========================
// 二、GPIO 支路控制
// =========================

/*
  把单个参考支路切到高阻态。
  输入：pin，某个参考支路 GPIO。
  输出：无。
  核心逻辑：
  - pinMode(INPUT) 让 GPIO 不再主动输出高/低电平。
  - digitalWrite(LOW) 用来避免后续误启内部上拉；这里不使用 INPUT_PULLUP。
*/
void setReferenceHighZ(uint8_t pin) {
  pinMode(pin, INPUT);
  digitalWrite(pin, LOW);
}

/*
  关闭全部参考支路。
  输入：无。
  输出：无。
  核心逻辑：
  - 每次测量前先全部高阻，避免多个参考电阻同时接入 TEST_X 造成并联误差。
*/
void disableAllReferences() {
  for (uint8_t i = 0; i < sizeof(REF_PINS) / sizeof(REF_PINS[0]); i++) {
    setReferenceHighZ(REF_PINS[i]);
  }
}

/*
  启用一个参考电阻支路。
  输入：range，要启用的档位。
  输出：无。
  核心逻辑：
  - 先全部高阻。
  - 再把选中 GPIO 输出 HIGH，让 3.3V 通过对应参考电阻送到 TEST_X。
*/
void enableReferenceHigh(const RefRange &range) {
  disableAllReferences();
  digitalWrite(range.pin, HIGH);
  pinMode(range.pin, OUTPUT);
  delay(RANGE_SETTLE_MS);
}

// =========================
// 三、ADC 采样与计算
// =========================

/*
  读取 TEST_X 的平均 ADC 值。
  输入：无，固定读取 GPIO34。
  输出：AdcSample。
  核心逻辑：
  - 同时读取 raw 和 calibrated mV。
  - 额外打印 raw 线性换算值，帮助判断 analogReadMilliVolts() 在低压段的偏移。
*/
AdcSample readAdcAverage() {
  uint32_t rawSum = 0;
  uint32_t mvSum = 0;

  for (uint16_t i = 0; i < SAMPLE_COUNT; i++) {
    rawSum += analogRead(PIN_ADC_TEST_X);
    mvSum += analogReadMilliVolts(PIN_ADC_TEST_X);
    delay(SAMPLE_DELAY_MS);
  }

  AdcSample sample;
  sample.raw = rawSum / SAMPLE_COUNT;
  sample.milliVolts = mvSum / SAMPLE_COUNT;
  sample.linearMilliVolts = sample.raw * GPIO_HIGH_MV / ADC_RAW_FULL_SCALE;
  return sample;
}

/*
  根据分压公式计算电阻。
  输入：
  - range：当前启用的参考电阻档位。
  - sample：当前 ADC 采样结果。
  输出：ResistanceResult。
  核心逻辑：
  - Vx = Vcc * Rx / (Rref + Rx)
  - Rx = Rref * Vx / (Vcc - Vx)
  - 这里第一版用 GPIO_HIGH_MV 作为 Vcc；后续可加入 Vcc 实测校准。
*/
ResistanceResult calculateResistance(const RefRange &range, const AdcSample &sample) {
  ResistanceResult result = {range, sample, 0.0f, 0.0f, false, "ok"};
  const float vxMv = sample.milliVolts;

  result.ratio = vxMv / GPIO_HIGH_MV;

  if (vxMv < ADC_LOW_CONFIDENCE_MV) {
    result.warning = "under_range_or_short";
    return result;
  }

  if (vxMv >= GPIO_HIGH_MV * OPEN_RATIO) {
    result.warning = "open_or_too_large";
    return result;
  }

  if (GPIO_HIGH_MV <= vxMv) {
    result.warning = "invalid_vcc";
    return result;
  }

  result.resistanceOhm = range.resistanceOhm * vxMv / (GPIO_HIGH_MV - vxMv);
  result.valid = true;
  result.warning = "ok";
  return result;
}

/*
  执行某个参考档的一次电阻测量。
  输入：range，参考档位。
  输出：ResistanceResult。
  核心逻辑：
  - 启用对应参考电阻。
  - 读取 TEST_X。
  - 套分压公式计算阻值。
  - 测完后不立刻关闭，因为连续测量时保持支路稳定更方便；下一次 enable 会统一关闭。
*/
ResistanceResult measureResistanceOnRange(const RefRange &range) {
  enableReferenceHigh(range);
  const AdcSample sample = readAdcAverage();
  return calculateResistance(range, sample);
}

// =========================
// 四、串口输出
// =========================

/*
  打印帮助信息。
  输入：无。
  输出：无，直接写 Serial。
*/
void printHelp() {
  Serial.println();
  Serial.println(F("=== ESP32 LCR tester bench firmware: GPIO ranges, no DAC ==="));
  Serial.println(F("Wiring: selected GPIO -- Rref -- TEST_X -- DUT -- GND"));
  Serial.println(F("ADC: GPIO34 connected to TEST_X"));
  Serial.println(F("GPIO25=1M, GPIO26=100k, GPIO27=10k, GPIO14=1k"));
  Serial.println(F("Command 1: measure resistor with 1k reference, for 100-2k ohm"));
  Serial.println(F("Command 0: measure resistor with 10k reference, for 2k-10k ohm"));
  Serial.println(F("Command a: auto resistor range, split near 2k ohm"));
  Serial.println(F("Command p: pause auto resistance print, recommended before capacitor test"));
  Serial.println(F("Command r: resume auto resistance print"));
  Serial.println(F("Command c: capacitor RC charge with 100k reference; discharge cap first"));
  Serial.println(F("Command h: show help"));
  Serial.println();
}

/*
  打印一次电阻测量结果。
  输入：result，电阻测量结果。
  输出：无，直接写 Serial。
*/
void printResistanceResult(const ResistanceResult &result) {
  Serial.print(F("range="));
  Serial.print(result.range.name);
  Serial.print(F(" Rref="));
  Serial.print(result.range.resistanceOhm, 0);
  Serial.print(F("ohm | raw="));
  Serial.print(result.sample.raw);
  Serial.print(F(" | mv_cal="));
  Serial.print(result.sample.milliVolts);
  Serial.print(F("mV | mv_linear="));
  Serial.print(result.sample.linearMilliVolts, 1);
  Serial.print(F("mV | ratio="));
  Serial.print(result.ratio, 4);
  Serial.print(F(" | status="));
  Serial.print(result.warning);

  if (result.valid) {
    Serial.print(F(" | Rx="));
    Serial.print(result.resistanceOhm, 1);
    Serial.print(F("ohm"));
  }

  Serial.println();
}

/*
  自动分档电阻测量。
  输入：无。
  输出：无，直接打印串口。
  核心逻辑：
  - 先使用 1k 档，因为它最适合今天正在测的 220Ω/1kΩ/1.8kΩ。
  - 如果 1k 档估算值小于 2kΩ，就采用 1k 档结果。
  - 如果 1k 档结果大于等于 2kΩ，再切换到 10k 档重测。
*/
void measureResistanceAuto() {
  ResistanceResult lowRange = measureResistanceOnRange(RANGE_1K);
  printResistanceResult(lowRange);

  if (lowRange.valid && lowRange.resistanceOhm < AUTO_RANGE_SPLIT_OHM) {
    Serial.println(F("auto_decision=use_R1K"));
    return;
  }

  ResistanceResult midRange = measureResistanceOnRange(RANGE_10K);
  printResistanceResult(midRange);
  Serial.println(F("auto_decision=use_R10K"));
}

// =========================
// 五、大电容 RC 充电测试
// =========================

/*
  读取一次快速 ADC 毫伏值。
  输入：无。
  输出：当前 TEST_X 毫伏值。
  核心逻辑：
  - RC 计时不适合每个点都做 128 次平均，否则时间会被采样过程拖长。
  - 这里用 analogReadMilliVolts() 直接读单点，满足第一版观察充电时间。
*/
uint16_t readAdcMilliVoltsFast() {
  return analogReadMilliVolts(PIN_ADC_TEST_X);
}

/*
  执行 100kΩ 参考电阻的大电容 RC 充电测量。
  输入：无。
  输出：无，直接打印串口。
  使用步骤：
  - 把电容接在 TEST_X 和 GND 之间。
  - 手动短接 TEST_X 到 GND 约 1~3 秒放电。
  - 松开放电短接。
  - 串口发送 c。
  核心逻辑：
  - 确认起始电压足够低。
  - GPIO26 输出 HIGH，经 100kΩ 给电容充电。
  - 记录 TEST_X 到达 0.632 * 3300mV 的时间。
  - C = t / R。
*/
void measureCapacitanceRc100k() {
  autoResistancePrintEnabled = false;
  disableAllReferences();
  delay(100);

  const uint16_t startMv = readAdcMilliVoltsFast();
  if (startMv > RC_DISCHARGED_LIMIT_MV) {
    Serial.print(F("cap_status=not_discharged | start_mv="));
    Serial.print(startMv);
    Serial.println(F(" | please short TEST_X to GND, release it, then send c again"));
    return;
  }

  const float targetMv = GPIO_HIGH_MV * RC_TARGET_RATIO;
  Serial.print(F("cap_start | Rcharge=100000ohm | target_mv="));
  Serial.print(targetMv, 1);
  Serial.print(F(" | start_mv="));
  Serial.println(startMv);

  enableReferenceHigh(RANGE_100K);
  const uint32_t startUs = micros();
  uint32_t elapsedUs = 0;
  uint16_t currentMv = 0;

  while (elapsedUs < RC_TIMEOUT_US) {
    currentMv = readAdcMilliVoltsFast();
    elapsedUs = micros() - startUs;

    if (currentMv >= targetMv) {
      const float elapsedSeconds = elapsedUs / 1000000.0f;
      const float capacitanceFarad = elapsedSeconds / R_100K_OHM;
      const float capacitanceMicroFarad = capacitanceFarad * 1000000.0f;

      Serial.print(F("cap_status=ok | elapsed_ms="));
      Serial.print(elapsedUs / 1000.0f, 2);
      Serial.print(F(" | final_mv="));
      Serial.print(currentMv);
      Serial.print(F(" | C="));
      Serial.print(capacitanceMicroFarad, 3);
      Serial.println(F("uF"));
      disableAllReferences();
      return;
    }

    delayMicroseconds(200);
  }

  Serial.print(F("cap_status=timeout | elapsed_ms="));
  Serial.print(elapsedUs / 1000.0f, 2);
  Serial.print(F(" | last_mv="));
  Serial.println(currentMv);
  disableAllReferences();
}

// =========================
// 六、串口命令与 Arduino 入口
// =========================

/*
  处理串口命令。
  输入：无。
  输出：无。
*/
void handleSerialCommands() {
  while (Serial.available() > 0) {
    const char command = Serial.read();

    if (command == 'h' || command == 'H') {
      printHelp();
    } else if (command == '1') {
      printResistanceResult(measureResistanceOnRange(RANGE_1K));
    } else if (command == '0') {
      printResistanceResult(measureResistanceOnRange(RANGE_10K));
    } else if (command == 'a' || command == 'A') {
      measureResistanceAuto();
    } else if (command == 'p' || command == 'P') {
      autoResistancePrintEnabled = false;
      disableAllReferences();
      Serial.println(F("auto_resistance_print=paused | all reference pins are high-Z"));
    } else if (command == 'r' || command == 'R') {
      autoResistancePrintEnabled = true;
      Serial.println(F("auto_resistance_print=resumed"));
    } else if (command == 'c' || command == 'C') {
      measureCapacitanceRc100k();
    } else if (command == '\r' || command == '\n' || command == ' ') {
      // 串口工具可能自动附带换行或空格；这些字符直接忽略。
    } else {
      Serial.print(F("unknown_command="));
      Serial.println(command);
      Serial.println(F("Use h for help."));
    }
  }
}

/*
  Arduino 初始化入口。
  输入：无。
  输出：无。
*/
void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(PIN_ADC_TEST_X, INPUT);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_ADC_TEST_X, ADC_11db);

  disableAllReferences();
  printHelp();
}

/*
  Arduino 主循环入口。
  输入：无。
  输出：无。
  核心逻辑：
  - 默认每 1 秒自动测一次电阻。
  - 串口命令可以随时触发指定档位或 RC 充电测试。
*/
void loop() {
  handleSerialCommands();

  static uint32_t lastAutoPrintMs = 0;
  const uint32_t nowMs = millis();

  if (autoResistancePrintEnabled && nowMs - lastAutoPrintMs >= 1000) {
    lastAutoPrintMs = nowMs;
    measureResistanceAuto();
  }
}
