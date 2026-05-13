#include <Arduino.h>

/*
  文件作用：
  - 这是“第一天最小闭环”的 ESP32 电阻分压测试程序。
  - 目标不是一次做完整 LCR 表，而是先证明最核心的一条链路成立：
    GPIO25(DAC1) 输出测试电压 -> 10kΩ 参考电阻 -> TEST_X -> 待测电阻 -> GND，
    同时 GPIO34(ADC1) 读取 TEST_X 的电压。

  当前面包板接线：
  - GPIO25(DAC1) ── 10kΩ 参考电阻 Rref ── TEST_X ── 待测电阻 Rx ── GND
  - GPIO34(ADC1) ───────────────────────── TEST_X

  串口命令：
  - h：打印帮助信息。
  - i：恢复使用 DAC 理论开路电压，适合现在“待测 10kΩ 已经接上”的情况。
  - o：记录真实开路电压。使用前必须先把待测电阻 Rx 从 TEST_X 和 GND 之间拔掉。

  为什么要保留“开路电压”这个概念：
  - 理想公式是 Vx = Vopen * Rx / (Rref + Rx)。
  - 反推得到 Rx = Rref * Vx / (Vopen - Vx)。
  - ESP32 DAC 不是精密电压源，ADC 也存在芯片差异，所以后续最好先开路测一次 Vopen。
*/

// GPIO25 是 ESP32 原版芯片的 DAC1 输出脚；这里用它给参考电阻提供测试激励。
constexpr uint8_t PIN_DAC = 25;

// GPIO34 是 ESP32 的 ADC1 输入脚；它只能输入，正适合固定监听 TEST_X。
constexpr uint8_t PIN_ADC = 34;

// 当前第一天实验只做 10kΩ 参考档；如果你实际电阻不是 10000Ω，要把这里改成实测值。
constexpr float RREF_OHM = 10000.0f;

// DAC 写入范围是 0~255；160 在 3.3V 理想满量程下约为 2.07V，离 ADC 顶部还有余量。
constexpr uint8_t DAC_OUTPUT_CODE = 160;

// 多次采样取平均可以压低面包板接触、电源纹波和 ADC 抖动带来的偶然误差。
constexpr uint16_t SAMPLE_COUNT = 128;

// 每次采样之间留 2ms，让 ADC 读数和面包板节点电压有一点稳定时间。
constexpr uint16_t SAMPLE_DELAY_MS = 2;

// ESP32 开发板常见供电是 3.3V；这里只用于“没有开路校准时”的 DAC 理论估算。
constexpr float IDEAL_DAC_FULL_SCALE_MV = 3300.0f;

// 如果 TEST_X 电压已经达到开路电压的 98%，分母太小，按开路或超大量程处理。
constexpr float OPEN_RATIO = 0.98f;

// 如果 TEST_X 电压低于 20mV，按短路或极小阻值处理，避免输出没有意义的小负数/抖动值。
constexpr float SHORT_LIMIT_MV = 20.0f;

/*
  AdcSample 保存一次“平均后的 ADC 采样结果”。
  - raw：ADC 原始码值，范围通常是 0~4095，用来观察底层读数是否正常。
  - milliVolts：Arduino-ESP32 根据校准信息换算出来的毫伏值，更适合参与计算。
*/
struct AdcSample {
  uint16_t raw;
  uint16_t milliVolts;
};

// 当前使用的开路电压，单位是 mV；启动时先用理论值，用户可以通过串口命令 o 替换成实测值。
float activeOpenVoltageMv = IDEAL_DAC_FULL_SCALE_MV * DAC_OUTPUT_CODE / 255.0f;

// 标记当前开路电压来自理论估算还是来自用户手动开路校准，方便串口输出时判断可信度。
bool hasMeasuredOpenVoltage = false;

/*
  读取 ADC 平均值。
  输入：无，函数内部固定读取 PIN_ADC。
  输出：AdcSample，包含平均 raw 和平均 mV。
  核心逻辑：
  - 每一轮同时读取 analogRead() 和 analogReadMilliVolts()。
  - analogRead() 方便看原始 ADC 码值。
  - analogReadMilliVolts() 会使用 Arduino-ESP32/ESP-IDF 提供的 ADC 校准能力，
    比我们手写 raw * 3.3 / 4095 更适合不同 ESP32 芯片。
*/
AdcSample readAdcAverage() {
  uint32_t rawSum = 0;      // 用 32 位累加，避免 128 次采样相加溢出。
  uint32_t mvSum = 0;       // 毫伏值同样累加后取平均。

  for (uint16_t i = 0; i < SAMPLE_COUNT; i++) {
    rawSum += analogRead(PIN_ADC);              // 读取原始 ADC 码值。
    mvSum += analogReadMilliVolts(PIN_ADC);     // 读取校准后的毫伏值。
    delay(SAMPLE_DELAY_MS);                     // 给模拟输入一点稳定时间。
  }

  AdcSample sample;                             // 用结构体把两个平均结果一起返回。
  sample.raw = rawSum / SAMPLE_COUNT;           // 整数平均，足够用于串口观察。
  sample.milliVolts = mvSum / SAMPLE_COUNT;     // 毫伏平均，后续用于电阻计算。
  return sample;
}

/*
  计算待测电阻。
  输入：
  - testVoltageMv：TEST_X 当前电压，单位 mV。
  - openVoltageMv：开路时 TEST_X 电压，单位 mV。
  输出：
  - 待测电阻，单位 Ω。
  核心逻辑：
  - 由分压公式 Rx = Rref * Vx / (Vopen - Vx) 反推。
  - 调用前必须保证 openVoltageMv > testVoltageMv，否则公式分母无效。
*/
float calculateResistanceOhm(float testVoltageMv, float openVoltageMv) {
  const float denominatorMv = openVoltageMv - testVoltageMv;  // 分压公式的分母。
  return RREF_OHM * testVoltageMv / denominatorMv;            // 返回估算阻值。
}

/*
  打印当前串口帮助。
  输入：无。
  输出：无，直接写 Serial。
  核心逻辑：
  - 把最关键的接线、命令和当前参数显示出来，避免每次都回头翻代码。
*/
void printHelp() {
  Serial.println();
  Serial.println(F("=== ESP32 resistor divider minimal loop ==="));
  Serial.println(F("Wiring: GPIO25(DAC1) -- Rref 10k -- TEST_X -- Rx -- GND"));
  Serial.println(F("ADC: GPIO34(ADC1) connected to TEST_X"));
  Serial.println(F("Command h: show this help"));
  Serial.println(F("Command i: use ideal DAC open voltage"));
  Serial.println(F("Command o: record measured open voltage; remove Rx before sending o"));
  Serial.print(F("Rref = "));
  Serial.print(RREF_OHM, 1);
  Serial.println(F(" ohm"));
  Serial.print(F("DAC code = "));
  Serial.println(DAC_OUTPUT_CODE);
  Serial.print(F("Active Vopen = "));
  Serial.print(activeOpenVoltageMv, 1);
  Serial.println(hasMeasuredOpenVoltage ? F(" mV measured") : F(" mV ideal"));
  Serial.println();
}

/*
  记录真实开路电压。
  输入：无，但使用前用户必须把待测电阻 Rx 拔掉。
  输出：无，成功时更新 activeOpenVoltageMv。
  核心逻辑：
  - 读取当前 TEST_X 电压。
  - 如果电压明显低于理论 DAC 输出，说明 Rx 可能还接着，拒绝把这个值当开路电压。
  - 这样可以避免把“10k/10k 分压后的约一半电压”误存成 Vopen，导致后续计算全错。
*/
void recordMeasuredOpenVoltage() {
  const AdcSample sample = readAdcAverage();                                    // 读取当前 TEST_X。
  const float idealOpenMv = IDEAL_DAC_FULL_SCALE_MV * DAC_OUTPUT_CODE / 255.0f; // 计算理论开路值。
  const float minimumReasonableOpenMv = idealOpenMv * 0.70f;                    // 低于 70% 基本不像开路。

  if (sample.milliVolts < minimumReasonableOpenMv) {
    Serial.println(F("[WARN] Open calibration rejected."));
    Serial.print(F("Measured TEST_X = "));
    Serial.print(sample.milliVolts);
    Serial.println(F(" mV, too low for open circuit."));
    Serial.println(F("Please remove Rx between TEST_X and GND, then send command o again."));
    return;
  }

  activeOpenVoltageMv = sample.milliVolts;     // 保存真实开路电压，后续测量全部用它。
  hasMeasuredOpenVoltage = true;               // 标记这个 Vopen 来自实测。

  Serial.print(F("[OK] Measured Vopen recorded: "));
  Serial.print(activeOpenVoltageMv, 1);
  Serial.println(F(" mV"));
}

/*
  恢复使用理论 DAC 开路电压。
  输入：无。
  输出：无，更新 activeOpenVoltageMv。
  核心逻辑：
  - 当你现在不想拔待测电阻，只想先看 10k/10k 是否大致闭环时，使用理论值最省事。
*/
void useIdealOpenVoltage() {
  activeOpenVoltageMv = IDEAL_DAC_FULL_SCALE_MV * DAC_OUTPUT_CODE / 255.0f;
  hasMeasuredOpenVoltage = false;

  Serial.print(F("[OK] Using ideal Vopen: "));
  Serial.print(activeOpenVoltageMv, 1);
  Serial.println(F(" mV"));
}

/*
  处理串口命令。
  输入：无，直接从 Serial 读取用户输入。
  输出：无。
  核心逻辑：
  - 非阻塞读取，避免因为等待串口输入而停止测量。
  - 只处理 h/i/o 三个命令，其他字符忽略并提示。
*/
void handleSerialCommands() {
  while (Serial.available() > 0) {
    const char command = Serial.read();       // 读取一个字符命令。

    if (command == 'h' || command == 'H') {
      printHelp();
    } else if (command == 'i' || command == 'I') {
      useIdealOpenVoltage();
    } else if (command == 'o' || command == 'O') {
      recordMeasuredOpenVoltage();
    } else if (command == '\r' || command == '\n' || command == ' ') {
      // 串口监视器经常会发送换行或空格；这些字符不是错误，直接忽略。
    } else {
      Serial.print(F("[WARN] Unknown command: "));
      Serial.println(command);
      Serial.println(F("Use h for help."));
    }
  }
}

/*
  打印一次测量结果。
  输入：无，内部读取 ADC 并使用当前 activeOpenVoltageMv 计算。
  输出：无，直接写 Serial。
  核心逻辑：
  - 先输出 raw/mV，方便看硬件是否接对。
  - 再根据 TEST_X 和 Vopen 的关系判断短路、开路或正常阻值。
*/
void printMeasurement() {
  const AdcSample sample = readAdcAverage();      // 读取当前 TEST_X 平均电压。
  const float testVoltageMv = sample.milliVolts;  // 转成 float，方便后续公式计算。

  Serial.print(F("raw="));
  Serial.print(sample.raw);
  Serial.print(F(" | Vx="));
  Serial.print(testVoltageMv, 1);
  Serial.print(F("mV | Vopen="));
  Serial.print(activeOpenVoltageMv, 1);
  Serial.print(hasMeasuredOpenVoltage ? F("mV(measured)") : F("mV(ideal)"));
  Serial.print(F(" | status="));

  if (testVoltageMv <= SHORT_LIMIT_MV) {
    Serial.println(F("short_or_too_small"));
    return;
  }

  if (testVoltageMv >= activeOpenVoltageMv * OPEN_RATIO) {
    Serial.println(F("open_or_too_large"));
    return;
  }

  if (activeOpenVoltageMv <= testVoltageMv) {
    Serial.println(F("invalid_vopen"));
    return;
  }

  const float rxOhm = calculateResistanceOhm(testVoltageMv, activeOpenVoltageMv); // 正常区间才计算阻值。
  const float ratio = testVoltageMv / activeOpenVoltageMv;                        // 10k/10k 时理论约 0.5。

  Serial.print(F("ok | Rx="));
  Serial.print(rxOhm, 1);
  Serial.print(F(" ohm | Vx/Vopen="));
  Serial.println(ratio, 4);
}

/*
  Arduino 初始化入口。
  输入：无。
  输出：无。
  核心逻辑：
  - 打开串口。
  - 配置 ADC 分辨率和衰减。
  - 配置 DAC 输出。
  - 打印帮助信息。
*/
void setup() {
  Serial.begin(115200);                         // PlatformIO 串口监视器也使用 115200。
  delay(1000);                                  // 等 USB 串口稳定，避免开头几行丢失。

  pinMode(PIN_ADC, INPUT);                      // GPIO34 是输入脚，这里显式标出来便于阅读。
  analogReadResolution(12);                     // ESP32 Arduino 常用 12 位 ADC：0~4095。
  analogSetPinAttenuation(PIN_ADC, ADC_11db);   // 11dB 衰减适合读取接近 3.3V 的电压范围。

  dacWrite(PIN_DAC, DAC_OUTPUT_CODE);           // 启动 DAC1 输出测试电压。
  delay(300);                                   // 给 DAC 输出和分压节点一点稳定时间。

  printHelp();                                  // 上电后先打印接线和命令说明。
}

/*
  Arduino 主循环入口。
  输入：无。
  输出：无。
  核心逻辑：
  - 每轮先处理用户串口命令。
  - 每约 1 秒打印一次测量结果。
*/
void loop() {
  handleSerialCommands();                       // 非阻塞处理 h/i/o 命令。

  static uint32_t lastPrintMs = 0;              // 记录上一次打印时间。
  const uint32_t nowMs = millis();              // 获取当前运行毫秒数。

  if (nowMs - lastPrintMs >= 1000) {
    lastPrintMs = nowMs;                        // 更新时间戳，保证约 1 秒输出一次。
    printMeasurement();                         // 输出当前测量结果。
  }
}
