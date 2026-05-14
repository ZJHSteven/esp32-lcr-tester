#include "hardware_diagnostic.h"
#include "adc_reader.h"
#include "config.h"
#include "hardware_control.h"

/*
  文件作用：
  - 这里实现 bring-up 专用硬件诊断命令。
  - 当前 110nF 电容和 10mH 电感都没有得到 LC 频率，说明问题很可能在硬件动作链路：
    继电器是否吸合、标准 L/C 是否接入、LC 是否起振、LM393 是否输出方波、GPIO32 是否收到方波。
  - 这些函数会输出非常直白的串口日志，方便一边看串口一边用万用表/示波器/耳朵确认。
*/

/*
  打印一个继电器控制脚当前的逻辑状态。
  输入：
  - label：人能看懂的继电器名字。
  - pin：对应 ESP32 控制脚。
  输出：串口文本。
  核心逻辑：
  - digitalRead 只能说明 ESP32 这一侧的逻辑电平，不能证明继电器触点真的闭合。
  - 所以后续仍然要用万用表量继电器触点 COM-NO 是否导通，或听继电器是否有“咔哒”声。
*/
static void printRelayControlLevel(const char *label, uint8_t pin) {
  Serial.print(F("relay_diag | "));
  Serial.print(label);
  Serial.print(F(" | gpio="));
  Serial.print(pin);
  Serial.print(F(" | level="));
  Serial.print(digitalRead(pin));
  Serial.print(F(" | active_level="));
  Serial.println(RELAY_ACTIVE_LEVEL ? 1 : 0);
}

/*
  打印两个 LC 继电器控制脚的当前状态。
  输入：
  - stage：当前诊断阶段名字。
  输出：串口文本。
  目的：
  - 用户在万用表蜂鸣档下确认了 NO2/COM/TEST_X 看起来是通的，
    但固件 `u` 读到 Lref ON 后 TEST_X 仍能被 1k 上拉到高电平。
  - 这类矛盾最常见的原因是：固件拉低的 IN 脚和人手量的继电器通道不是同一路，
    或继电器模块触发极性/通道编号和代码假设不一致。
  - 因此这里把 GPIO18/GPIO19 的实时电平直接打印出来，方便对照继电器模块上的 IN1/IN2 指示灯。
*/
static void printLcRelayControlSnapshot(const char *stage) {
  Serial.print(F("relay_control_snapshot | stage="));
  Serial.print(stage);
  Serial.print(F(" | cref_gpio="));
  Serial.print(PIN_RELAY_CREF);
  Serial.print('=');
  Serial.print(digitalRead(PIN_RELAY_CREF));
  Serial.print(F(" | lref_gpio="));
  Serial.print(PIN_RELAY_LREF);
  Serial.print('=');
  Serial.print(digitalRead(PIN_RELAY_LREF));
  Serial.print(F(" | active_level="));
  Serial.print(RELAY_ACTIVE_LEVEL ? 1 : 0);
  Serial.print(F(" | idle_high_z="));
  Serial.println(RELAY_IDLE_AS_HIGH_Z ? 1 : 0);
}

/*
  继电器动作诊断。
  输入：无。
  输出：串口文本。
  操作方法：
  - 发送命令后，程序会依次吸合 Cref 继电器和 Lref 继电器，每路保持 2 秒。
  - 这 2 秒内可以听继电器是否有声音，也可以用万用表量对应触点是否导通。
  - 如果 GPIO 电平变化了但继电器没动作，优先查继电器模块 VCC/GND/JD-VCC/IN 极性。
*/
void runRelayActuationDiagnostic() {
  Serial.println();
  Serial.println(F("=== Relay actuation diagnostic ==="));
  Serial.println(F("Watch relay click or measure COM-NO continuity during each 2s window."));

  setAllHardwareIdle();
  delay(200);

  Serial.println(F("relay_diag | CREF relay should be ACTIVE for 2s"));
  setCrefRelay(true);
  delay(50);
  printRelayControlLevel("CREF", PIN_RELAY_CREF);
  delay(2000);
  setRelaysIdle();
  Serial.println(F("relay_diag | CREF relay back to idle"));
  delay(600);

  Serial.println(F("relay_diag | LREF relay should be ACTIVE for 2s"));
  setLrefRelay(true);
  delay(50);
  printRelayControlLevel("LREF", PIN_RELAY_LREF);
  delay(2000);
  setRelaysIdle();
  Serial.println(F("relay_diag | LREF relay back to idle"));

  setAllHardwareIdle();
  Serial.println(F("relay_diag_done | hardware=idle"));
  Serial.println();
}

/*
  GPIO32 频率输入电平诊断。
  输入：无。
  输出：串口文本。
  核心逻辑：
  - 快速读取 GPIO32 的数字电平，统计高电平样本、低电平样本和跳变次数。
  - 如果 LC 正在振荡且 LM393 输出到了 GPIO32，通常应该能看到 transitions > 0。
  - 如果 high_samples 或 low_samples 一边倒，说明 GPIO32 可能被固定在高/低电平，或者根本没有方波。
*/
void runLcInputLevelDiagnostic() {
  Serial.println();
  Serial.println(F("=== LC input level diagnostic on GPIO32 ==="));
  Serial.println(F("Expected with oscillator running: transitions should be greater than 0."));

  setLcFrequencyInputIdle();

  uint16_t highSamples = 0;
  uint16_t lowSamples = 0;
  uint16_t transitions = 0;
  int previousLevel = digitalRead(PIN_LC_FREQ_INPUT);

  for (uint16_t i = 0; i < 1000; i++) {
    const int level = digitalRead(PIN_LC_FREQ_INPUT);
    if (level == HIGH) {
      highSamples++;
    } else {
      lowSamples++;
    }
    if (level != previousLevel) {
      transitions++;
      previousLevel = level;
    }
    delayMicroseconds(200);
  }

  Serial.print(F("lc_input_diag | high_samples="));
  Serial.print(highSamples);
  Serial.print(F(" | low_samples="));
  Serial.print(lowSamples);
  Serial.print(F(" | transitions="));
  Serial.print(transitions);
  Serial.print(F(" | final_level="));
  Serial.println(previousLevel);
  Serial.println();
}

/*
  RC 充电波形诊断。
  输入：无。
  输出：串口文本。
  核心逻辑：
  - 先用 GPIO16 放电，再启用 GPIO26 + 100kΩ 给 TEST_X 充电。
  - 打印 0ms、1ms、2ms、5ms、10ms、20ms、50ms、100ms 的 TEST_X 电压。
  - 110nF 电容用 100kΩ 充电时，理论时间常数约 11ms；
    如果 0ms 或 1ms 就直接到 3V，说明电容没有真实挂在 TEST_X-GND 上，或充电支路没有经过电容形成 RC。
*/
void runRcChargeWaveformDiagnostic() {
  const uint16_t sampleTimesMs[] = {0, 1, 2, 5, 10, 20, 50, 100};

  Serial.println();
  Serial.println(F("=== RC charge waveform diagnostic: GPIO26 + 100k -> TEST_X ==="));
  Serial.println(F("For 100nF~110nF, voltage should rise over about 10ms, not instantly at 0ms."));

  disableAllReferenceRanges();
  setDischargeMos(true);
  delay(CAP_AUTO_DISCHARGE_MS);
  setDischargeMos(false);
  delay(20);

  const uint16_t startMv = readAdcMilliVoltsFast();
  Serial.print(F("rc_wave | after_discharge_mv="));
  Serial.println(startMv);

  const uint32_t startUs = micros();
  enableReferenceRangeNoSettle(RANGE_100K);

  for (uint8_t i = 0; i < sizeof(sampleTimesMs) / sizeof(sampleTimesMs[0]); i++) {
    const uint32_t targetUs = static_cast<uint32_t>(sampleTimesMs[i]) * 1000UL;
    while (micros() - startUs < targetUs) {
      delayMicroseconds(50);
    }

    Serial.print(F("rc_wave | t_ms="));
    Serial.print(sampleTimesMs[i]);
    Serial.print(F(" | mv="));
    Serial.println(readAdcMilliVoltsFast());
  }

  setAllHardwareIdle();
  Serial.println(F("rc_wave_done | hardware=idle"));
  Serial.println();
}

/*
  LM393 阈值翻转诊断。
  输入：无。
  输出：串口文本。
  核心逻辑：
  - 不使用 LC、不使用继电器、不使用敲钟法。
  - 先把 TEST_X 放电到低电平，再用 GPIO26 + 100kΩ 给 TEST_X 充电。
  - 在充电过程中同时读取：
    1) GPIO34 ADC 看到的 TEST_X 电压；
    2) GPIO32 看到的 LM393 输出电平。
  - 如果 TEST_X 明明从低于 1.65V 充到高于 1.65V，而 GPIO32 完全不翻转，
    就说明问题在 LM393 输入极性、VREF、输出上拉、GPIO32 连接或 LM393 芯片本身。
  - 如果 GPIO32 能翻转，说明 LM393 链路基本活着，LC/敲钟问题就回到“振铃不过阈值/没有振铃”。
*/
void runLm393ThresholdDiagnostic() {
  const uint16_t sampleTimesMs[] = {0, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000};

  Serial.println();
  Serial.println(F("=== LM393 threshold diagnostic: RC ramp TEST_X and watch GPIO32 ==="));
  Serial.println(F("Keep DUT as capacitor or leave TEST_X open; expected: GPIO32 should change when TEST_X crosses LM393_VREF."));

  setAllHardwareIdle();
  setDischargeMos(true);
  delay(300);
  setDischargeMos(false);
  delay(20);
  setLcFrequencyInputIdle();

  const uint16_t startMv = readAdcMilliVoltsFast();
  const int startLevel = digitalRead(PIN_LC_FREQ_INPUT);
  Serial.print(F("lm393_diag_start | mv="));
  Serial.print(startMv);
  Serial.print(F(" | gpio32="));
  Serial.println(startLevel);

  const uint32_t startUs = micros();
  enableReferenceRangeNoSettle(RANGE_100K);

  int previousLevel = startLevel;
  uint8_t transitionCount = 0;

  for (uint8_t i = 0; i < sizeof(sampleTimesMs) / sizeof(sampleTimesMs[0]); i++) {
    const uint32_t targetUs = static_cast<uint32_t>(sampleTimesMs[i]) * 1000UL;
    while (micros() - startUs < targetUs) {
      const int liveLevel = digitalRead(PIN_LC_FREQ_INPUT);
      if (liveLevel != previousLevel) {
        transitionCount++;
        previousLevel = liveLevel;
      }
      delayMicroseconds(100);
    }

    const uint16_t mv = readAdcMilliVoltsFast();
    const int level = digitalRead(PIN_LC_FREQ_INPUT);
    if (level != previousLevel) {
      transitionCount++;
      previousLevel = level;
    }

    Serial.print(F("lm393_diag | t_ms="));
    Serial.print(sampleTimesMs[i]);
    Serial.print(F(" | mv="));
    Serial.print(mv);
    Serial.print(F(" | gpio32="));
    Serial.println(level);
  }

  setAllHardwareIdle();
  Serial.print(F("lm393_diag_done | transitions="));
  Serial.print(transitionCount);
  Serial.print(F(" | final_gpio32="));
  Serial.println(previousLevel);
  Serial.println();
}

/*
  Lref 直流夹位诊断。
  输入：无。
  输出：串口文本。
  背景：
  - 如果 Lref=1mH 的一端真实接到 TEST_X，另一端真实接到 GND，那么它在直流下近似一根低阻导线。
  - 因此当 Lref 继电器吸合后，再用 100kΩ 或 1kΩ 从 3.3V 拉 TEST_X，TEST_X 应该仍然接近 0V。
  - 现在敲钟实验里，GPIO17 通过 220Ω 能把 TEST_X 拉到 3113mV，这与“1mH 已经接到 TEST_X-GND”矛盾。
  - 所以本诊断不看振荡，只看最基本的直流夹位：Lref 继电器吸合时，TEST_X 到底有没有被电感拉向 GND。
  操作：
  - DUT 可继续接 100nF 电容；这个测试主要看 Lref 标准电感支路。
  - 发送命令后，会分别打印 Lref 关闭/打开时，100k 和 1k 上拉下的 TEST_X 电压。
*/
void runLrefDcClampDiagnostic() {
  Serial.println();
  Serial.println(F("=== Lref DC clamp diagnostic ==="));
  Serial.println(F("Expected if Lref really connects TEST_X to GND: with Lref ON, 100k/1k pull-up voltage should stay near 0mV."));
  Serial.println(F("This version keeps each phase for a few seconds so you can measure TEST_X-GND and relay contacts at the same time."));

  setAllHardwareIdle();
  printLcRelayControlSnapshot("all_idle_start");
  setDischargeMos(true);
  delay(200);
  setDischargeMos(false);
  delay(20);

  enableReferenceRange(RANGE_100K);
  const uint16_t lrefOff100kMv = readAdcMilliVoltsFast();
  disableAllReferenceRanges();

  setLrefRelay(true);
  printLcRelayControlSnapshot("lref_on_no_pull_hold_5s");
  Serial.println(F("lref_clamp_phase | lref=ON | pullup=none | hold_ms=5000 | measure TEST_X-GND resistance now"));
  delay(5000);
  const uint16_t lrefOnNoPullMv = readAdcMilliVoltsFast();

  delay(150);
  enableReferenceRange(RANGE_100K);
  printLcRelayControlSnapshot("lref_on_100k_pull_hold_3s");
  Serial.println(F("lref_clamp_phase | lref=ON | pullup=100k | hold_ms=3000 | voltage should stay near 0mV if Lref is really grounded"));
  delay(3000);
  const uint16_t lrefOn100kMv = readAdcMilliVoltsFast();
  disableAllReferenceRanges();

  enableReferenceRange(RANGE_1K);
  printLcRelayControlSnapshot("lref_on_1k_pull_hold_3s");
  Serial.println(F("lref_clamp_phase | lref=ON | pullup=1k | hold_ms=3000 | strongest DC clamp test"));
  delay(3000);
  const uint16_t lrefOn1kMv = readAdcMilliVoltsFast();
  disableAllReferenceRanges();

  setRelaysIdle();
  printLcRelayControlSnapshot("lref_off_1k_pull");
  delay(80);
  enableReferenceRange(RANGE_1K);
  const uint16_t lrefOff1kMv = readAdcMilliVoltsFast();
  disableAllReferenceRanges();

  setDischargeMos(true);
  delay(80);
  enableReferenceRange(RANGE_1K);
  const uint16_t forcedDischarge1kMv = readAdcMilliVoltsFast();
  disableAllReferenceRanges();
  setDischargeMos(false);

  Serial.print(F("lref_clamp | off_100k_mv="));
  Serial.print(lrefOff100kMv);
  Serial.print(F(" | on_no_pull_mv="));
  Serial.print(lrefOnNoPullMv);
  Serial.print(F(" | on_100k_mv="));
  Serial.print(lrefOn100kMv);
  Serial.print(F(" | on_1k_mv="));
  Serial.print(lrefOn1kMv);
  Serial.print(F(" | off_1k_mv="));
  Serial.print(lrefOff1kMv);
  Serial.print(F(" | forced_discharge_1k_mv="));
  Serial.println(forcedDischarge1kMv);

  if (lrefOn100kMv < 300 && lrefOn1kMv < 800) {
    Serial.println(F("lref_clamp_status=ok_low_impedance_path_present"));
  } else if (forcedDischarge1kMv < 300) {
    Serial.println(F("lref_clamp_status=adc_can_see_ground_but_lref_does_not_clamp_check_channel_mapping_or_actual_gnd"));
  } else {
    Serial.println(F("lref_clamp_status=adc_ground_reference_problem_check_discharge_mos_or_adc_test_x_node"));
  }

  setAllHardwareIdle();
  printLcRelayControlSnapshot("all_idle_done");
  Serial.println(F("lref_clamp_done | hardware=idle"));
  Serial.println();
}
