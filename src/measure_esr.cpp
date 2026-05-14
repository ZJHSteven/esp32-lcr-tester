#include "measure_esr.h"
#include "adc_reader.h"
#include "config.h"
#include "hardware_control.h"

/*
  文件作用：
  - 通过 GPIO17 + 220Ω 给电容一个短脉冲。
  - ESP32 ADC 观察 TEST_X 初始跳变幅度。
  - 由于 ESP32 ADC 不是高速示波器，第一版只输出趋势等级，不承诺精密 ESR 欧姆值。
*/

/*
  对 TEST_X 做一次短放电。
  输入：无。
  输出：放电后的毫伏值。
  核心逻辑：
  - ESR 趋势测试前必须尽量清空电容残余电压。
*/
static uint16_t dischargeBeforeEsrPulse() {
  disableAllReferenceRanges();
  setEsrPulseHighZ();
  setDischargeMos(true);
  delay(200);
  setDischargeMos(false);
  delay(20);
  return readAdcMilliVoltsFast();
}

/*
  测 ESR 趋势。
  输入：无。
  输出：MeasurementResult。
  核心逻辑：
  - 放电。
  - GPIO17 输出短 HIGH 脉冲。
  - 在脉冲结束前后读取 ADC 的峰值近似。
  - 根据跳变幅度分 LOW/MID/HIGH。
*/
MeasurementResult measureEsrTrend() {
  MeasurementResult result = makeEmptyResult(ComponentType::Capacitor, "esr_unknown");

  const uint16_t startMv = dischargeBeforeEsrPulse();
  if (startMv > CAP_DISCHARGED_LIMIT_MV) {
    result.status = "discharge_failed";
    result.esrLevel = EsrLevel::Unknown;
    result.esrPulseMilliVolts = startMv;
    setAllHardwareIdle();
    return result;
  }

  uint16_t peakMv = startMv;
  setEsrPulseLevel(true);
  const uint32_t startUs = micros();
  while (micros() - startUs < ESR_PULSE_US) {
    const uint16_t mv = readAdcMilliVoltsFast();
    if (mv > peakMv) {
      peakMv = mv;
    }
  }
  setEsrPulseHighZ();

  const uint16_t deltaMv = peakMv > startMv ? peakMv - startMv : 0;
  result.esrPulseMilliVolts = deltaMv;
  result.status = "trend_only";

  if (deltaMv < ESR_LOW_LIMIT_MV) {
    result.esrLevel = EsrLevel::Low;
  } else if (deltaMv < ESR_HIGH_LIMIT_MV) {
    result.esrLevel = EsrLevel::Mid;
  } else {
    result.esrLevel = EsrLevel::High;
  }

  setAllHardwareIdle();
  return result;
}
