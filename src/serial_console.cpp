#include "serial_console.h"
#include "display_ui.h"
#include "ad9833_driver.h"
#include "hardware_diagnostic.h"
#include "hardware_control.h"
#include "identify.h"
#include "measure_capacitor.h"
#include "measure_esr.h"
#include "measure_lc.h"
#include "measure_ringdown.h"
#include "measure_resistor.h"
#include "records.h"
#include "web_server.h"

/*
  文件作用：
  - 这里是电脑串口监视器与固件之间的“人工调试入口”。
  - 当前 bring-up 阶段，串口命令比按键/OLED 更适合快速验证每个支路。
  - 等硬件确认稳定后，再把这些命令背后的函数接到 OLED 和按键状态机。
*/

static bool autoResistancePrintEnabled = false;

/*
  AD9833 独立正弦输出诊断。
  输入：无。
  输出：串口文本，同时让 AD9833 持续输出 1kHz 正弦。
  核心逻辑：
  - 这条命令只验证 AD9833 模块本体和它的 SPI 控制线，不依赖 74HC14、MCPWM、继电器或 TEST_X。
  - 先调用 setAllHardwareIdle()，确保参考电阻、放电 MOS、ESR 脉冲、继电器都不干扰当前实验。
  - PGA/数字电位器使用去年 signal-gen 项目的默认值 68，便于和旧成功工程对照。
  - 输出保持打开，方便示波器持续观察；需要停止时发送 s 命令。
*/
static void runAd9833StandaloneSineOutput() {
  constexpr uint8_t STANDALONE_PGA_RAW = 68;
  constexpr float STANDALONE_SINE_HZ = 1000.0f;

  setAllHardwareIdle();
  ad9833SetPgaRaw(STANDALONE_PGA_RAW);
  ad9833SetSineFrequency(STANDALONE_SINE_HZ);

  Serial.println(F("ad9833_standalone_sine_start"));
  Serial.println(F("  scope_probe=PGA_OUT"));
  Serial.println(F("  scope_ground=ESP32_GND_or_AD9833_GND"));
  Serial.println(F("  expected_wave=sine"));
  Serial.print(F("  frequency_hz="));
  Serial.println(STANDALONE_SINE_HZ, 2);
  Serial.print(F("  pga_raw="));
  Serial.println(STANDALONE_PGA_RAW);
  Serial.println(F("  stop_command=s"));
  printAd9833Status();
}

/*
  AD9833 PGA 档位自动扫幅诊断。
  输入：无。
  输出：串口文本，同时让 AD9833 在 1kHz 下依次切换多个 PGA raw 值。
  核心逻辑：
  - 当前示波器已经证明 PGA raw=68 时能看到 1kHz，但幅度只有约 100mV 量级。
  - 74HC14 的输入前端是 100nF 交流耦合 + 100k/100k 中点偏置；交流信号会叠加在约 1.65V 上。
  - 如果 PGA 幅度太小，74HC14 输入只会在中点附近轻微摆动，可能跨不过施密特触发阈值。
  - 本函数从 0 扫到 255，每档保持 1 秒，方便用示波器观察幅度阶梯变化。
  - 为了避免 256 个档位扫 4 分多钟，第一版按 16 为步进粗扫，并额外补最后的 255 档。
  - 扫描结束后保持最大档 255 输出，方便继续观察；需要停止时发送 s 命令。
*/
static void runAd9833StandalonePgaSweep() {
  constexpr float SWEEP_SINE_HZ = 1000.0f;
  constexpr uint16_t HOLD_MS_PER_STEP = 1000;
  constexpr uint8_t PGA_STEP = 16;

  setAllHardwareIdle();
  ad9833SetSineFrequency(SWEEP_SINE_HZ);

  Serial.println(F("ad9833_pga_sweep_start"));
  Serial.println(F("  scope_probe=PGA_OUT_first_then_REF_IN_after_100nF_bias"));
  Serial.println(F("  scope_ground=ESP32_GND_or_AD9833_GND"));
  Serial.print(F("  frequency_hz="));
  Serial.println(SWEEP_SINE_HZ, 2);

  for (uint16_t value = 0; value <= 240; value += PGA_STEP) {
    ad9833SetPgaRaw(static_cast<uint8_t>(value));
    Serial.print(F("ad9833_pga_sweep_step | pga_raw="));
    Serial.print(value);
    Serial.print(F(" | hold_ms="));
    Serial.println(HOLD_MS_PER_STEP);
    delay(HOLD_MS_PER_STEP);
  }

  ad9833SetPgaRaw(255);
  Serial.print(F("ad9833_pga_sweep_step | pga_raw="));
  Serial.print(255);
  Serial.print(F(" | hold_ms="));
  Serial.println(HOLD_MS_PER_STEP);
  delay(HOLD_MS_PER_STEP);

  ad9833SetPgaRaw(255);
  Serial.println(F("ad9833_pga_sweep_done | pga_raw=255 | output_still_on | stop_command=s"));
  printAd9833Status();
}

/*
  打印帮助信息。
  输入：无。
  输出：串口文本。
*/
void printConsoleHelp() {
  Serial.println();
  Serial.println(F("=== ESP32 LCR tester: schematic bring-up firmware ==="));
  printHardwarePinMap();
  Serial.println(F("Commands:"));
  Serial.println(F("  h : show this help"));
  Serial.println(F("  o : open-circuit self-test, keep TEST_X empty"));
  Serial.println(F("  d : DUT diagnostic, connect known resistor between TEST_X and GND"));
  Serial.println(F("  1 : measure resistor with 1k reference"));
  Serial.println(F("  0 : measure resistor with 10k reference"));
  Serial.println(F("  a : one-shot auto resistor range"));
  Serial.println(F("  x : full auto identify R/C/L according to final plan"));
  Serial.println(F("  l : measure inductor by LC frequency, Cref relay"));
  Serial.println(F("  k : measure small capacitor by LC frequency, Lref relay"));
  Serial.println(F("  i : AD9833 standalone 1kHz sine output, PGA=68, stays on until s"));
  Serial.println(F("  2 : AD9833 PGA amplitude sweep 0..255 step 16, 1kHz, 1s per step"));
  Serial.println(F("  3 : REF/SENSE direct GPIO diagnostic, 1k/5k/10k/50k, no relay"));
  Serial.println(F("  4 : REF/SENSE GPIO diagnostic with Lref relay active"));
  Serial.println(F("  f : AD9833/74HC14/MCPWM phase bring-up, no relay, keep TEST_X open"));
  Serial.println(F("  g : ringdown experiment, ESR pulse knocks Lref + DUT capacitor"));
  Serial.println(F("  t : relay actuation diagnostic, Cref/Lref active windows"));
  Serial.println(F("  y : LC input GPIO32 level diagnostic"));
  Serial.println(F("  j : LM393 threshold diagnostic, RC ramp TEST_X and watch GPIO32"));
  Serial.println(F("  u : Lref DC clamp diagnostic, verify Lref relay really pulls TEST_X through inductor"));
  Serial.println(F("  z : RC charge waveform diagnostic, GPIO26 + 100k"));
  Serial.println(F("  v : calibrate RC open voltage, keep TEST_X empty"));
  Serial.println(F("  n : calibrate RC open capacitance offset, keep TEST_X empty"));
  Serial.println(F("  e : ESR trend pulse test"));
  Serial.println(F("  q : print latest 5 records"));
  Serial.println(F("  b : refresh OLED latest records / print OLED status"));
  Serial.println(F("  w : start WiFi/Web on demand, then print API status"));
  Serial.println(F("  m : enable periodic auto resistor print"));
  Serial.println(F("  p : pause periodic print and set hardware idle"));
  Serial.println(F("  c : capacitor RC test, auto discharge by GPIO16 then charge by 100k"));
  Serial.println(F("  s : set all hardware idle immediately"));
  Serial.println();
  Serial.println(F("Suggested first test: leave TEST_X open, send command 'x'."));
  Serial.println();
}

/*
  查询是否开启周期性自动电阻输出。
  输入：无。
  输出：true 表示 main loop 可以每秒自动测一次电阻。
*/
bool isAutoResistancePrintEnabled() {
  return autoResistancePrintEnabled;
}

/*
  处理串口命令。
  输入：无，函数内部从 Serial 读取字符。
  输出：串口文本和测量动作。
*/
void handleSerialConsole() {
  while (Serial.available() > 0) {
    const char command = Serial.read();

    if (command == 'h' || command == 'H') {
      printConsoleHelp();
    } else if (command == 'o' || command == 'O') {
      autoResistancePrintEnabled = false;
      runOpenCircuitSelfTest();
    } else if (command == 'd' || command == 'D') {
      autoResistancePrintEnabled = false;
      runAllRangeResistanceDiagnostic();
    } else if (command == '1') {
      autoResistancePrintEnabled = false;
      printResistanceResult(measureResistanceOnRange(RANGE_1K));
    } else if (command == '0') {
      autoResistancePrintEnabled = false;
      printResistanceResult(measureResistanceOnRange(RANGE_10K));
    } else if (command == 'a' || command == 'A') {
      autoResistancePrintEnabled = false;
      measureResistanceAuto();
    } else if (command == 'x' || command == 'X') {
      autoResistancePrintEnabled = false;
      const MeasurementResult result = identifyComponent();
      printMeasurementResult(result);
    } else if (command == 'l' || command == 'L') {
      autoResistancePrintEnabled = false;
      const MeasurementResult result = measureInductorWithCref();
      recordsAdd(result);
      printMeasurementResult(result);
    } else if (command == 'k' || command == 'K') {
      autoResistancePrintEnabled = false;
      const MeasurementResult result = measureSmallCapacitorWithLref();
      recordsAdd(result);
      printMeasurementResult(result);
    } else if (command == 'i' || command == 'I') {
      autoResistancePrintEnabled = false;
      runAd9833StandaloneSineOutput();
    } else if (command == '2') {
      autoResistancePrintEnabled = false;
      runAd9833StandalonePgaSweep();
    } else if (command == '3') {
      autoResistancePrintEnabled = false;
      runPhaseDigitalInputDiagnostic();
    } else if (command == '4') {
      autoResistancePrintEnabled = false;
      runPhaseLrefInputDiagnostic();
    } else if (command == 'f' || command == 'F') {
      autoResistancePrintEnabled = false;
      runPhaseOpenCircuitBringup();
    } else if (command == 'g' || command == 'G') {
      autoResistancePrintEnabled = false;
      const MeasurementResult result = measureSmallCapacitorByRingdownExperiment();
      recordsAdd(result);
      printMeasurementResult(result);
    } else if (command == 't' || command == 'T') {
      autoResistancePrintEnabled = false;
      runRelayActuationDiagnostic();
    } else if (command == 'y' || command == 'Y') {
      autoResistancePrintEnabled = false;
      runLcInputLevelDiagnostic();
    } else if (command == 'j' || command == 'J') {
      autoResistancePrintEnabled = false;
      runLm393ThresholdDiagnostic();
    } else if (command == 'u' || command == 'U') {
      autoResistancePrintEnabled = false;
      runLrefDcClampDiagnostic();
    } else if (command == 'z' || command == 'Z') {
      autoResistancePrintEnabled = false;
      runRcChargeWaveformDiagnostic();
    } else if (command == 'v' || command == 'V') {
      autoResistancePrintEnabled = false;
      calibrateRcOpenVoltage();
    } else if (command == 'n' || command == 'N') {
      autoResistancePrintEnabled = false;
      calibrateRcOpenCapacitanceOffset();
    } else if (command == 'e' || command == 'E') {
      autoResistancePrintEnabled = false;
      const MeasurementResult result = measureEsrTrend();
      recordsAdd(result);
      printMeasurementResult(result);
    } else if (command == 'q' || command == 'Q') {
      printRecords();
    } else if (command == 'b' || command == 'B') {
      printDisplayStatus();
      displayShowRecords();
    } else if (command == 'w' || command == 'W') {
      startWebServerOnDemand();
    } else if (command == 'm' || command == 'M') {
      autoResistancePrintEnabled = true;
      Serial.println(F("auto_resistance_print=enabled"));
    } else if (command == 'p' || command == 'P') {
      autoResistancePrintEnabled = false;
      ad9833DisableOutput();
      setAllHardwareIdle();
      Serial.println(F("auto_resistance_print=paused | hardware=idle | ad9833=reset"));
    } else if (command == 'c' || command == 'C') {
      autoResistancePrintEnabled = false;
      MeasurementResult result = measureCapacitanceWithRc100kResult();
      if (strcmp(result.status, "ok") == 0) {
        const MeasurementResult esr = measureEsrTrend();
        result.esrLevel = esr.esrLevel;
        result.esrPulseMilliVolts = esr.esrPulseMilliVolts;
      }
      recordsAdd(result);
      printMeasurementResult(result);
    } else if (command == 's' || command == 'S') {
      autoResistancePrintEnabled = false;
      ad9833DisableOutput();
      setAllHardwareIdle();
      Serial.println(F("hardware=idle | ad9833=reset"));
    } else if (command == '\r' || command == '\n' || command == ' ') {
      // 串口监视器常常自动追加换行或空格；这些字符不代表真实命令，直接忽略。
    } else {
      Serial.print(F("unknown_command="));
      Serial.println(command);
      Serial.println(F("Use h for help."));
    }
  }
}
