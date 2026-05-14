#include "measure_resistor.h"

/*
  文件作用：
  - 这里重写电阻测量逻辑，不再沿用昨晚的临时单文件代码。
  - 公式仍然是经典分压法，但状态判断更贴近正式接线 bring-up：
    1) 低压：短路、阻值太低、档位太大。
    2) 高压：开路或阻值超出当前档位。
    3) 中间电压：按分压公式计算电阻。
*/

/*
  根据某个参考档和 ADC 样本计算未知电阻。
  输入：
  - range：当前启用的参考电阻档位。
  - sample：TEST_X 的 ADC 平均读数。
  输出：ResistanceResult。
  核心逻辑：
  - Vx = Vcc * Rx / (Rref + Rx)
  - Rx = Rref * Vx / (Vcc - Vx)
  - bring-up 阶段先用 3300mV 作为 Vcc，后续再加入开路电压校准。
*/
static ResistanceResult calculateResistance(const RefRange &range, const AdcSample &sample) {
  ResistanceResult result = {range, sample, 0.0f, 0.0f, false, "ok"};
  const float vxMv = sample.milliVolts;

  result.ratio = vxMv / GPIO_HIGH_MV;

  if (vxMv < ADC_LOW_CONFIDENCE_MV) {
    result.status = "low_voltage_short_or_under_range";
    return result;
  }

  if (vxMv >= OPEN_DETECT_MV) {
    result.status = "open_or_above_range";
    return result;
  }

  if (vxMv >= GPIO_HIGH_MV) {
    result.status = "invalid_adc_above_vcc";
    return result;
  }

  result.resistanceOhm = range.resistanceOhm * vxMv / (GPIO_HIGH_MV - vxMv);
  result.valid = true;
  result.status = "ok";
  return result;
}

/*
  使用指定参考档测一次电阻。
  输入：range，例如 RANGE_1K 或 RANGE_10K。
  输出：ResistanceResult。
  核心逻辑：
  - 先启用对应参考电阻。
  - 等硬件控制层完成稳定等待。
  - 读取平均 ADC。
  - 计算并返回结果。
*/
ResistanceResult measureResistanceOnRange(const RefRange &range) {
  enableReferenceRange(range);
  const AdcSample sample = readAdcAverage();
  return calculateResistance(range, sample);
}

/*
  返回自动分档电阻测量结果。
  输入：无。
  输出：ResistanceResult。
  核心逻辑：
  - 与 measureResistanceAuto() 的串口输出逻辑一致。
  - 但本函数返回结果，供自动识别和 Web API 复用。
*/
ResistanceResult measureResistanceAutoResult() {
  ResistanceResult lowRange = measureResistanceOnRange(RANGE_1K);

  if (lowRange.valid && lowRange.resistanceOhm < AUTO_RANGE_SPLIT_OHM) {
    return lowRange;
  }

  ResistanceResult midRange = measureResistanceOnRange(RANGE_10K);
  if (midRange.valid) {
    return midRange;
  }

  // 如果 10k 档也无效，就优先返回 10k 档结果，因为它对开路/高阻判断更有代表性。
  return midRange;
}

/*
  把自动电阻测量包装成统一 MeasurementResult。
  输入：无。
  输出：MeasurementResult。
*/
MeasurementResult measureResistanceAsMeasurement() {
  const ResistanceResult resistor = measureResistanceAutoResult();

  if (resistor.valid) {
    MeasurementResult result = makeEmptyResult(ComponentType::Resistor, "ok");
    result.value = resistor.resistanceOhm;
    result.unit = "ohm";
    return result;
  }

  if (strcmp(resistor.status, "open_or_above_range") == 0) {
    return makeEmptyResult(ComponentType::Open, resistor.status);
  }

  if (strcmp(resistor.status, "low_voltage_short_or_under_range") == 0) {
    return makeEmptyResult(ComponentType::Short, resistor.status);
  }

  return makeEmptyResult(ComponentType::Unknown, resistor.status);
}

/*
  打印一次电阻测量结果。
  输入：result，电阻测量结果。
  输出：串口文本。
*/
void printResistanceResult(const ResistanceResult &result) {
  Serial.print(F("resistor | range="));
  Serial.print(result.range.name);
  Serial.print(F(" | Rref="));
  Serial.print(result.range.resistanceOhm, 0);
  Serial.print(F("ohm | "));
  printAdcSample(result.sample);
  Serial.print(F(" | ratio="));
  Serial.print(result.ratio, 4);
  Serial.print(F(" | status="));
  Serial.print(result.status);

  if (result.valid) {
    Serial.print(F(" | Rx="));
    Serial.print(result.resistanceOhm, 1);
    Serial.print(F("ohm"));
  }

  Serial.println();
}

/*
  自动电阻分档测量。
  输入：无。
  输出：串口文本。
  核心逻辑：
  - 先用 1k 档测一次，保护低阻端精度。
  - 如果 1k 档有效且低于 2kΩ，采用 1k 档。
  - 如果 1k 档显示开路/高阻/超量程，再用 10k 档重测。
*/
void measureResistanceAuto() {
  const ResistanceResult lowRange = measureResistanceOnRange(RANGE_1K);
  printResistanceResult(lowRange);

  if (lowRange.valid && lowRange.resistanceOhm < AUTO_RANGE_SPLIT_OHM) {
    Serial.println(F("auto_range_decision=use_R1K"));
    return;
  }

  const ResistanceResult midRange = measureResistanceOnRange(RANGE_10K);
  printResistanceResult(midRange);
  Serial.println(F("auto_range_decision=use_R10K_or_open"));
}

/*
  TEST_X 开路自检。
  输入：无。
  输出：串口文本。
  使用场景：
  - 你现在说 TX/TEST_X 什么都不接，就是这个命令最适合的状态。
  - 程序会逐个启用 1M/100k/10k/1k 参考档。
  - 正常开路时，TEST_X 应被拉到接近高电平或 ADC 高端；如果某档明显低压，
    优先怀疑该支路电阻接错、TEST_X 被短到 GND、放电 MOS 没关或继电器误接入。
*/
void runOpenCircuitSelfTest() {
  const RefRange ranges[] = {RANGE_1M, RANGE_100K, RANGE_10K, RANGE_1K};

  Serial.println();
  Serial.println(F("=== Open circuit self-test: keep DUT clip empty ==="));
  Serial.println(F("Expected: every range should read near high level, not near 0mV."));

  for (uint8_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
    ResistanceResult result = measureResistanceOnRange(ranges[i]);
    Serial.print(F("open_test | "));
    printResistanceResult(result);
  }

  disableAllReferenceRanges();
  Serial.println(F("open_test_done | all reference ranges high-Z"));
  Serial.println();
}

/*
  全参考档电阻诊断。
  输入：无。
  输出：串口文本。
  使用场景：
  - 当你已经在 TEST_X 和 GND 之间接了一个已知电阻，例如 10kΩ，
    但自动识别仍然显示 OPEN 时，先运行本命令。
  - 本命令会按 1MΩ、100kΩ、10kΩ、1kΩ 四个支路逐个测量。
  - 这样可以快速判断问题到底在软件阈值，还是某个参考电阻支路没有接到 TEST_X。
  读数判断：
  - 10kΩ DUT + 1MΩ 参考：TEST_X 理论约 33mV，会显示低压/低量程，不应该显示 3V 高电平。
  - 10kΩ DUT + 10kΩ 参考：TEST_X 理论约 1.65V，应能算出接近 10kΩ。
  - 四档全部高电平：优先查 DUT 是否真的一端接 TEST_X、另一端接 GND，或 GND 是否共地。
*/
void runAllRangeResistanceDiagnostic() {
  const RefRange ranges[] = {RANGE_1M, RANGE_100K, RANGE_10K, RANGE_1K};

  Serial.println();
  Serial.println(F("=== DUT resistance diagnostic: connect known resistor between TEST_X and GND ==="));
  Serial.println(F("Example for 10k DUT: R1M should be very low, R10K should be near half-scale."));

  for (uint8_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
    ResistanceResult result = measureResistanceOnRange(ranges[i]);
    Serial.print(F("dut_diag | "));
    printResistanceResult(result);
  }

  disableAllReferenceRanges();
  Serial.println(F("dut_diag_done | all reference ranges high-Z"));
  Serial.println();
}
