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

static float rcAdcFullScaleMilliVolts = DEFAULT_RC_ADC_FULL_SCALE_MV;
static float rcOpenCapacitanceOffsetUf = 0.0f;

/*
  读取当前 RC 电容测量使用的 ADC 高端校准值。
  输入：无。
  输出：当前高端校准电压，单位 mV。
  核心逻辑：
  - RC 充电法必须按“实际读到的最终电压”的 63.2% 判断时间常数。
  - ESP32 ADC 的 analogReadMilliVolts() 高端不一定等于 3300mV；
    当前实物开路高端常见约 3113mV，所以这里维护一个运行时校准值。
*/
float getRcAdcFullScaleMilliVolts() {
  return rcAdcFullScaleMilliVolts;
}

/*
  读取当前 RC 电容零点补偿值。
  输入：无。
  输出：空接时测到的等效电容，单位 uF。
  背景：
  - 当前 AD9833/74HC14/面包板前端即使断掉明显的 100nF 和 Rdrive 支路，
    TEST_X 上仍可能有几十 nF 级别的等效寄生电容。
  - 如果不扣掉这个零点，自动识别会把空接误判成小电容。
*/
float getRcOpenCapacitanceOffsetUf() {
  return rcOpenCapacitanceOffsetUf;
}

/*
  开路校准 RC 充电高端电压。
  输入：无，要求 TEST_X 当前空接。
  输出：串口打印校准结果。
  核心逻辑：
  - 关闭所有支路，确认硬件处于安全态。
  - 启用 GPIO26 + 100kΩ 参考支路，让 TEST_X 被拉到本系统能读到的高端。
  - 读取平均 ADC 毫伏值，并保存为后续 RC 充电目标的 full_scale_mv。
  - 注意：这是运行时参数，重启后会恢复 config.h 里的默认值；后续可再做 NVS 持久化。
*/
void calibrateRcOpenVoltage() {
  Serial.println(F("rc_open_cal_start | keep TEST_X empty/open"));

  setAllHardwareIdle();
  delay(100);
  enableReferenceRange(RANGE_100K);

  const AdcSample sample = readAdcAverage();
  rcAdcFullScaleMilliVolts = sample.milliVolts;
  disableAllReferenceRanges();

  Serial.print(F("rc_open_cal | "));
  printAdcSample(sample);
  Serial.print(F(" | saved_full_scale_mv="));
  Serial.println(rcAdcFullScaleMilliVolts, 1);
  Serial.println(F("rc_open_cal_done | use this value for later RC capacitor measurements until reset"));
}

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
  执行一次原始 RC 电容测量。
  输入：
  - timeoutUs：超时时间。
  - subtractOpenOffset：true 表示从结果里扣掉空接零点。
  输出：MeasurementResult。
  核心逻辑：
  - 这个函数是 RC 测量的底层实现。
  - 校准空接零点时必须拿“原始值”，不能再扣自己；
    正常测 DUT 时才扣掉 rcOpenCapacitanceOffsetUf。
*/
static MeasurementResult measureCapacitanceWithRc100kInternal(uint32_t timeoutUs, bool subtractOpenOffset) {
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

  const float fullScaleMv = getRcAdcFullScaleMilliVolts();
  const float targetMv = afterDischargeMv + (fullScaleMv - afterDischargeMv) * RC_TARGET_RATIO;
  Serial.print(F("cap_charge | Rcharge=100000ohm | target_mv="));
  Serial.print(targetMv, 1);
  Serial.print(F(" | full_scale_mv="));
  Serial.print(fullScaleMv, 1);
  Serial.print(F(" | open_offset="));
  Serial.print(rcOpenCapacitanceOffsetUf, 6);
  Serial.print(F("uF | start_mv="));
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
      const float rawCapacitanceFarad = elapsedSeconds / R_100K_OHM;
      const float rawCapacitanceMicroFarad = rawCapacitanceFarad * 1000000.0f;
      float correctedCapacitanceMicroFarad = rawCapacitanceMicroFarad;

      if (subtractOpenOffset) {
        correctedCapacitanceMicroFarad -= rcOpenCapacitanceOffsetUf;
        if (correctedCapacitanceMicroFarad < 0.0f) {
          correctedCapacitanceMicroFarad = 0.0f;
        }
      }

      Serial.print(F("cap_status=ok | elapsed_ms="));
      Serial.print(elapsedUs / 1000.0f, 2);
      Serial.print(F(" | final_mv="));
      Serial.print(currentMv);
      Serial.print(F(" | C_raw="));
      Serial.print(rawCapacitanceMicroFarad, 6);
      Serial.print(F("uF | C="));
      Serial.print(correctedCapacitanceMicroFarad, 6);
      Serial.println(F("uF"));
      setAllHardwareIdle();
      result.value = correctedCapacitanceMicroFarad;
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

  if (currentMv > afterDischargeMv + CAP_RC_PROBE_SLOW_RISE_MV) {
    result.status = "slow_charge_detected";
  } else {
    result.status = "timeout_or_no_capacitance";
  }
  return result;
}

/*
  校准 RC 空接电容零点。
  输入：无，要求 TEST_X 当前空接，不接 DUT。
  输出：串口日志，并保存 rcOpenCapacitanceOffsetUf。
  核心逻辑：
  - 空接时跑一次短 RC 测量。
  - 如果空接能测出 0.0868uF，后续 DUT 测量统一扣掉 0.0868uF。
  - 这是软件补偿，不等于硬件修好；硬件仍应尽量断开 LC 前端、缩短 TEST_X、减少寄生。
*/
void calibrateRcOpenCapacitanceOffset() {
  Serial.println(F("rc_open_cap_cal_start | keep TEST_X empty/open"));

  const MeasurementResult raw = measureCapacitanceWithRc100kInternal(1000000UL, false);
  if (strcmp(raw.status, "ok") == 0) {
    rcOpenCapacitanceOffsetUf = raw.value;
    Serial.print(F("rc_open_cap_cal | saved_open_offset="));
    Serial.print(rcOpenCapacitanceOffsetUf, 6);
    Serial.println(F("uF"));
  } else {
    rcOpenCapacitanceOffsetUf = 0.0f;
    Serial.print(F("rc_open_cap_cal | failed_status="));
    Serial.print(raw.status);
    Serial.println(F(" | saved_open_offset=0.000000uF"));
  }

  Serial.println(F("rc_open_cap_cal_done"));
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
  return measureCapacitanceWithRc100kInternal(timeoutUs, true);
}

MeasurementResult measureCapacitanceWithRc100kResult() {
  return measureCapacitanceWithRc100kResult(CAP_RC_TIMEOUT_US);
}

void measureCapacitanceWithRc100k() {
  const MeasurementResult result = measureCapacitanceWithRc100kResult();
  printMeasurementResult(result);
}
