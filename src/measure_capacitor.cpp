#include "measure_capacitor.h"
#include "adc_reader.h"
#include "config.h"
#include "hardware_control.h"

/*
  文件作用：
  - 这里实现正式原理图里的“大电容 RC 测量”。
  - 与昨晚临时手动放电不同，现在优先使用 GPIO16 控制 NMOS 自动放电。
  - 仍然保留放电后电压检查：如果 MOS 接线或电容极性有问题，程序会拒绝开始计时。
*/

/*
  用 GPIO16 打开放电 MOS，把 TEST_X 拉到 GND。
  输入：无。
  输出：放电后的 TEST_X 电压，单位 mV。
  核心逻辑：
  - 测电容前必须先清空残余电荷，否则 RC 起点不为 0，计算会偏大或偏小。
  - 放电时先关闭所有参考支路，避免 GPIO26/100k 等还在给电容充电。
*/
static uint16_t dischargeTestNodeBeforeCapTest() {
  disableAllReferenceRanges();
  setDischargeMos(true);
  delay(CAP_AUTO_DISCHARGE_MS);
  setDischargeMos(false);
  delay(50);
  return readAdcMilliVoltsFast();
}

/*
  执行 100kΩ RC 充电测电容。
  输入：无。
  输出：串口文本。
  接线要求：
  - 电容一端接 TEST_X，另一端接 GND。
  - 如果是电解电容，负极必须接 GND。
  核心逻辑：
  - 先自动放电。
  - 放电合格后，GPIO26 通过 100kΩ 给电容充电。
  - 记录达到 63.2% * 3.3V 的时间。
  - C = t / R。
*/
MeasurementResult measureCapacitanceWithRc100kResult(uint32_t timeoutUs) {
  Serial.println(F("cap_rc_start | connect capacitor between TEST_X and GND"));

  MeasurementResult result = makeEmptyResult(ComponentType::Capacitor, "unknown");

  const uint16_t afterDischargeMv = dischargeTestNodeBeforeCapTest();
  if (afterDischargeMv > CAP_DISCHARGED_LIMIT_MV) {
    Serial.print(F("cap_status=discharge_failed | after_discharge_mv="));
    Serial.print(afterDischargeMv);
    Serial.println(F(" | check GPIO16 NMOS, capacitor polarity, and TEST_X wiring"));
    setAllHardwareIdle();
    result.status = "discharge_failed";
    return result;
  }

  const float targetMv = RC_ADC_FULL_SCALE_MV * RC_TARGET_RATIO;
  Serial.print(F("cap_charge | Rcharge=100000ohm | target_mv="));
  Serial.print(targetMv, 1);
  Serial.print(F(" | full_scale_mv="));
  Serial.print(RC_ADC_FULL_SCALE_MV, 1);
  Serial.print(F(" | start_mv="));
  Serial.println(afterDischargeMv);

  const uint32_t startUs = micros();
  enableReferenceRangeNoSettle(RANGE_100K);
  uint32_t elapsedUs = 0;
  uint16_t currentMv = 0;

  while (elapsedUs < timeoutUs) {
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
      setAllHardwareIdle();
      result.value = capacitanceMicroFarad;
      result.unit = "uF";
      result.status = "ok";
      return result;
    }

    delayMicroseconds(200);
  }

  Serial.print(F("cap_status=timeout | elapsed_ms="));
  Serial.print(elapsedUs / 1000.0f, 2);
  Serial.print(F(" | last_mv="));
  Serial.println(currentMv);
  setAllHardwareIdle();

  // 自动识别会先用 3 秒短探测，避免开路或异常状态让用户等很久。
  // 但大电容的正常充电本来就很慢：100uF 通过 100kΩ 充电，到 63.2% 大约需要 10 秒。
  // 所以“3 秒没到目标电压”不能一律当失败；如果电压已经明显上升，
  // 说明 DUT 很可能是大电容，应让自动识别重新跑一次完整 35 秒 RC 测量。
  if (currentMv > afterDischargeMv + CAP_RC_PROBE_SLOW_RISE_MV) {
    result.status = "slow_charge_detected";
  } else {
    result.status = "timeout_or_no_capacitance";
  }
  return result;
}

MeasurementResult measureCapacitanceWithRc100kResult() {
  return measureCapacitanceWithRc100kResult(CAP_RC_TIMEOUT_US);
}

void measureCapacitanceWithRc100k() {
  const MeasurementResult result = measureCapacitanceWithRc100kResult();
  printMeasurementResult(result);
}
