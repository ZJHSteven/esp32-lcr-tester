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
  Serial.println(F("  w : print WiFi/Web API status"));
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
      printWebStatus();
    } else if (command == 'm' || command == 'M') {
      autoResistancePrintEnabled = true;
      Serial.println(F("auto_resistance_print=enabled"));
    } else if (command == 'p' || command == 'P') {
      autoResistancePrintEnabled = false;
      setAllHardwareIdle();
      Serial.println(F("auto_resistance_print=paused | hardware=idle"));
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
      setAllHardwareIdle();
      Serial.println(F("hardware=idle"));
    } else if (command == '\r' || command == '\n' || command == ' ') {
      // 串口监视器常常自动追加换行或空格；这些字符不代表真实命令，直接忽略。
    } else {
      Serial.print(F("unknown_command="));
      Serial.println(command);
      Serial.println(F("Use h for help."));
    }
  }
}
