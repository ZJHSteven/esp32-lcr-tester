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
  return result.type == ComponentType::Capacitor && strcmp(result.status, "ok") == 0 && result.value >= CAP_RC_AUTO_MIN_VALID_UF;
}

/*
  判断 LC 路径返回的结果是否已经足够作为“自动识别成功”。
  输入：result，来自电感或小电容扫频模块的统一测量结果。
  输出：true 表示虽然仍需后续校准，但当前已经扫到了可信候选，不应再被 x 当成 NO_EXIST/UNKNOWN。
  核心逻辑：
  - 当前 `measureInductorWithCref()` / `measureSmallCapacitorWithLref()` 的设计是：
    一旦扫到可用候选，就返回实际类型 + 数值，但 status 不是最终 `ok`，
    而是 `phase_candidate_needs_calibration`，提醒“现在是 bring-up 候选值，不是最终标定版”。
  - 之前 identify() 只接受 status=ok，结果导致：
    手动发 `l` 能看到 1mH 候选，发 `x` 却把同一个候选当失败，最后落到 UNKNOWN/OPEN。
  - 这里把“类型正确 + 数值大于 0 + status=phase_candidate_needs_calibration”也视为自动识别成功，
    这样自动识别和单独测量命令的判定口径才一致。
*/
static bool isAcceptableLcAutoIdentifyResult(const MeasurementResult &result) {
  const bool isLcType =
    result.type == ComponentType::Inductor || result.type == ComponentType::SmallCapacitor;

  if (!isLcType) {
    return false;
  }

  if (strcmp(result.status, "ok") == 0) {
    return result.value > 0.0f;
  }

  if (strcmp(result.status, "phase_candidate_needs_calibration") == 0) {
    return result.value > 0.0f && result.frequencyHz >= PHASE_MIN_VALID_FREQUENCY_HZ;
  }

  return false;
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
  用更低阻值参考档确认直流上是否仍然像开路。
  输入：无。
  输出：MeasurementResult。
  核心逻辑：
  - 如果 TEST_X 真的什么都没接，那么 10kΩ 档和 1kΩ 档也都会被拉到高电平。
  - 如果 TEST_X 接了 10kΩ 到 GND，那么 10kΩ 档应读到约半电源电压，1kΩ 档也应读到明显低于开路的电压。
  - 如果这里测到有效电阻，就返回 RESISTOR；如果测到低压短路，就返回 SHORT。
  - 如果仍然高电平，只能说明“直流像开路”，还不能最终返回 OPEN。
    原因是小电容在直流下天然不导通，也会像开路；必须继续尝试 RC/LC。
*/
static MeasurementResult confirmDcOpenWithStrongReferenceRanges() {
  Serial.println(F("open_probe_confirm | R1M looks open, checking R10K/R1K before RC/LC tests"));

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

  return makeEmptyResult(ComponentType::Unknown, "dc_open_confirmed_keep_testing");
}

/*
  尝试非电阻测量路径。
  输入：无。
  输出：MeasurementResult。
  核心逻辑：
  - 直流无法区分“真开路”和“小电容”，所以这里集中尝试 RC 与 LC。
  - 大电容优先走 100kΩ RC 曲线；测到有效充电曲线后再附带 ESR 趋势。
  - LC 电感和 LC 小电容只在频率有效时返回 ok；没有频率时只打印 no_frequency，不伪造数值。
*/
static MeasurementResult tryReactiveComponentPaths() {
  MeasurementResult capacitor = measureCapacitanceWithRc100kResult(CAP_RC_PROBE_TIMEOUT_US);

  if (strcmp(capacitor.status, "slow_charge_detected") == 0) {
    Serial.println(F("cap_probe_slow_charge | voltage rose during short probe, running full 35s RC measurement"));
    capacitor = measureCapacitanceWithRc100kResult();
  }

  if (isValidCapacitanceResult(capacitor)) {
    MeasurementResult esr = measureEsrTrend();
    capacitor.esrLevel = esr.esrLevel;
    capacitor.esrPulseMilliVolts = esr.esrPulseMilliVolts;
    return capacitor;
  }

  printMeasurementResult(capacitor);

  MeasurementResult inductor = measureInductorWithCref();
  printMeasurementResult(inductor);
  if (isAcceptableLcAutoIdentifyResult(inductor)) {
    Serial.println(F("identify_lc_accept | path=inductor | reason=phase_candidate_or_ok"));
    return inductor;
  }

  MeasurementResult smallCap = measureSmallCapacitorWithLref();
  printMeasurementResult(smallCap);
  if (isAcceptableLcAutoIdentifyResult(smallCap)) {
    Serial.println(F("identify_lc_accept | path=small_capacitor | reason=phase_candidate_or_ok"));
    return smallCap;
  }

  Serial.println(F("identify_lc_reject | reason=no_acceptable_lc_candidate"));

  return makeEmptyResult(ComponentType::Unknown, "reactive_paths_not_identified");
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
    MeasurementResult dcResult = confirmDcOpenWithStrongReferenceRanges();
    if (dcResult.type == ComponentType::Resistor || dcResult.type == ComponentType::Short) {
      recordsAdd(dcResult);
      return dcResult;
    }

    MeasurementResult reactive = tryReactiveComponentPaths();
    if (reactive.type == ComponentType::Capacitor || reactive.type == ComponentType::Inductor || reactive.type == ComponentType::SmallCapacitor) {
      recordsAdd(reactive);
      return reactive;
    }

    MeasurementResult open = makeEmptyResult(ComponentType::Open, "open_after_dc_rc_lc_checks");
    recordsAdd(open);
    return open;
  }

  MeasurementResult resistor = measureResistanceAsMeasurement();
  printMeasurementResult(resistor);

  if (resistor.type == ComponentType::Resistor) {
    recordsAdd(resistor);
    return resistor;
  }

  if (resistor.type == ComponentType::Open) {
    Serial.println(F("resistor_stage_open | keep testing RC/LC before final OPEN"));
    MeasurementResult reactive = tryReactiveComponentPaths();
    if (reactive.type == ComponentType::Capacitor || reactive.type == ComponentType::Inductor || reactive.type == ComponentType::SmallCapacitor) {
      recordsAdd(reactive);
      return reactive;
    }

    MeasurementResult open = makeEmptyResult(ComponentType::Open, "open_after_resistor_rc_lc_checks");
    recordsAdd(open);
    return open;
  }

  MeasurementResult reactive = tryReactiveComponentPaths();
  if (reactive.type == ComponentType::Capacitor || reactive.type == ComponentType::Inductor || reactive.type == ComponentType::SmallCapacitor) {
    recordsAdd(reactive);
    return reactive;
  }

  MeasurementResult unknown = makeEmptyResult(ComponentType::Unknown, "not_identified");
  recordsAdd(unknown);
  return unknown;
}
