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
  开路轻探测。
  输入：无。
  输出：true 表示 TEST_X 像开路。
  核心逻辑：
  - 最终方案第 7 节明确先做 1MΩ 轻探测。
  - 不能直接从 1k/10k 电阻档开始，否则开路和继电器误接入都可能被误判成低压异常。
*/
static bool isOpenByOneMegaProbe() {
  const ResistanceResult probe = measureResistanceOnRange(RANGE_1M);
  printResistanceResult(probe);
  return strcmp(probe.status, "open_or_above_range") == 0;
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
    MeasurementResult open = makeEmptyResult(ComponentType::Open, "open_by_1m_probe");
    recordsAdd(open);
    return open;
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
