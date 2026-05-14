#include "identify.h"
#include "measure_capacitor.h"
#include "measure_esr.h"
#include "measure_lc.h"
#include "measure_resistor.h"
#include "records.h"

/*
  文件作用：
  - 把文档里的自动识别流程落成代码。
  - 当前仍然是第一版实物调试状态机，重点是“不误报、不伪造结果、状态清楚”。
  - 真正精度要靠后续标准元件校准和阈值调参。
*/

/*
  判断 RC 电容结果是否可信。
  输入：result，大电容 RC 测量结果。
  输出：true 表示可判定为电容。
  核心逻辑：
  - 只有 status=ok 才接受。
  - timeout / discharge_failed 都不能当电容值。
*/
static bool isValidCapacitanceResult(const MeasurementResult &result) {
  return result.type == ComponentType::Capacitor && strcmp(result.status, "ok") == 0 && result.value > 0.0f;
}

/*
  1MΩ 开路轻探测。
  输入：无。
  输出：true 表示 TEST_X 像开路。
  核心逻辑：
  - 最终方案第 7 节明确先做 1MΩ 轻探测。
  - 但是 1MΩ 只能当“轻探测”，不能单独当最终结论。
  - 本轮实测发现：如果 GPIO25/1M 支路没有真实接到 TEST_X，或者 DUT 没有和 GND 形成回路，
    1M 探测会读到高电平，从而把接上的 10kΩ 错判成 OPEN。
  - 所以后面必须再用 10kΩ/1kΩ 参考档做“强确认”，确认也接近高电平时才最终判 OPEN。
*/
static bool isOpenByOneMegaProbe() {
  const ResistanceResult probe = measureResistanceOnRange(RANGE_1M);
  printResistanceResult(probe);
  return strcmp(probe.status, "open_or_above_range") == 0;
}

/*
  用更低阻值参考档确认“真的开路”。
  输入：无。
  输出：MeasurementResult。
  核心逻辑：
  - 如果 TEST_X 真的什么都没接，那么 10kΩ 档和 1kΩ 档也都会被拉到高电平。
  - 如果 TEST_X 接了 10kΩ 到 GND，那么 10kΩ 档应读到约半电源电压，1kΩ 档也应读到明显低于开路的电压。
  - 如果这里测到有效电阻，就返回 RESISTOR；如果测到低压短路，就返回 SHORT；如果仍然高电平，才返回 OPEN。
*/
static MeasurementResult confirmOpenWithStrongReferenceRanges() {
  Serial.println(F("open_probe_confirm | R1M looks open, checking R10K/R1K before final OPEN"));

  const ResistanceResult tenK = measureResistanceOnRange(RANGE_10K);
  printResistanceResult(tenK);
  if (tenK.valid) {
    MeasurementResult resistor = makeEmptyResult(ComponentType::Resistor, "ok_after_open_probe_confirm");
    resistor.value = tenK.resistanceOhm;
    resistor.unit = "ohm";
    return resistor;
  }
  if (strcmp(tenK.status, "low_voltage_short_or_under_range") == 0) {
    return makeEmptyResult(ComponentType::Short, "short_seen_on_R10K_confirm");
  }

  const ResistanceResult oneK = measureResistanceOnRange(RANGE_1K);
  printResistanceResult(oneK);
  if (oneK.valid) {
    MeasurementResult resistor = makeEmptyResult(ComponentType::Resistor, "ok_after_open_probe_confirm");
    resistor.value = oneK.resistanceOhm;
    resistor.unit = "ohm";
    return resistor;
  }
  if (strcmp(oneK.status, "low_voltage_short_or_under_range") == 0) {
    return makeEmptyResult(ComponentType::Short, "short_seen_on_R1K_confirm");
  }

  return makeEmptyResult(ComponentType::Open, "open_confirmed_by_R1M_R10K_R1K");
}

/*
  执行自动识别。
  输入：无，默认 DUT 接在 TEST_X 和 GND。
  输出：MeasurementResult。
  状态机：
  - 电阻测量能直接给有效阻值 -> RESISTOR。
  - 电阻结果是开路 -> OPEN。
  - 低压/短路/未知 -> 尝试 RC。
  - RC 有充电曲线 -> CAPACITOR，并补 ESR 趋势。
  - RC 不成立 -> 试 LC 电感，再试 LC 小电容。
  - 全部不成立 -> UNKNOWN。
*/
MeasurementResult identifyComponent() {
  Serial.println(F("identify_start"));

  if (isOpenByOneMegaProbe()) {
    MeasurementResult confirmed = confirmOpenWithStrongReferenceRanges();
    if (confirmed.type == ComponentType::Open || confirmed.type == ComponentType::Resistor || confirmed.type == ComponentType::Short) {
      recordsAdd(confirmed);
      return confirmed;
    }
  }

  MeasurementResult resistor = measureResistanceAsMeasurement();
  printMeasurementResult(resistor);

  if (resistor.type == ComponentType::Resistor || resistor.type == ComponentType::Open) {
    recordsAdd(resistor);
    return resistor;
  }

  MeasurementResult capacitor = measureCapacitanceWithRc100kResult(CAP_RC_PROBE_TIMEOUT_US);
  printMeasurementResult(capacitor);

  if (isValidCapacitanceResult(capacitor)) {
    MeasurementResult esr = measureEsrTrend();
    capacitor.esrLevel = esr.esrLevel;
    capacitor.esrPulseMilliVolts = esr.esrPulseMilliVolts;
    recordsAdd(capacitor);
    return capacitor;
  }

  MeasurementResult inductor = measureInductorWithCref();
  printMeasurementResult(inductor);
  if (inductor.type == ComponentType::Inductor && strcmp(inductor.status, "ok") == 0) {
    recordsAdd(inductor);
    return inductor;
  }

  MeasurementResult smallCap = measureSmallCapacitorWithLref();
  printMeasurementResult(smallCap);
  if (smallCap.type == ComponentType::SmallCapacitor && strcmp(smallCap.status, "ok") == 0) {
    recordsAdd(smallCap);
    return smallCap;
  }

  MeasurementResult unknown = makeEmptyResult(ComponentType::Unknown, "not_identified");
  recordsAdd(unknown);
  return unknown;
}
