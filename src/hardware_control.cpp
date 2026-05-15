#include "hardware_control.h"

/*
  文件作用：
  - 这里是本固件的“硬件安全层”。
  - 所有连接到 TEST_X 的主动支路，都必须能被这里一键切到安全空闲态。
  - bring-up 阶段最怕的不是测不准，而是某个 GPIO 默认输出把 TEST_X 拉坏、把参考支路并联、
    或把继电器支路误接入。因此这里的代码宁可保守，也不追求一步到位全自动。
*/

const RefRange RANGE_1M = {"R1M", PIN_R_1M, R_1M_OHM, "open/high impedance probe"};
const RefRange RANGE_100K = {"R100K", PIN_R_100K, R_100K_OHM, "RC capacitor charge"};
const RefRange RANGE_10K = {"R10K", PIN_R_10K, R_10K_OHM, "2k-10k resistor range"};
const RefRange RANGE_1K = {"R1K", PIN_R_1K, R_1K_OHM, "100-2k resistor range"};

// 所有参考电阻 GPIO 放在数组里，便于统一关闭，防止多个参考电阻同时并到 TEST_X。
constexpr uint8_t REFERENCE_PINS[] = {PIN_R_1M, PIN_R_100K, PIN_R_10K, PIN_R_1K};

/*
  把一个参考电阻 GPIO 切成高阻态。
  输入：pin，某个参考支路 GPIO。
  输出：无。
  核心逻辑：
  - pinMode(INPUT) 让 GPIO 不主动输出电平。
  - digitalWrite(LOW) 关闭潜在的输出锁存高电平；本项目不使用 INPUT_PULLUP。
*/
static void setReferenceHighZ(uint8_t pin) {
  pinMode(pin, INPUT);
  digitalWrite(pin, LOW);
}

/*
  初始化所有已知硬件引脚。
  输入：无。
  输出：无。
  核心逻辑：
  - ADC 脚只设为输入。
  - 其他主动控制脚先进入最安全状态。
  - 注意：继电器模块有些是低电平触发，有些是高电平触发；当前先保持高阻，不主动吸合。
*/
void initializeHardwarePins() {
  pinMode(PIN_ADC_TEST_X, INPUT);
  pinMode(PIN_PHASE_REF_CAPTURE, INPUT);
  pinMode(PIN_PHASE_SENSE_CAPTURE, INPUT);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_ADC_TEST_X, ADC_11db);

  setAllHardwareIdle();
}

/*
  全系统安全空闲态。
  输入：无。
  输出：无。
  核心逻辑：
  - 关闭所有参考电阻支路。
  - 关闭放电 MOS，避免一直短接 TEST_X 到 GND。
  - ESR 脉冲脚高阻，避免 220Ω 支路误加电。
  - 继电器控制脚高阻，避免 LC 支路误吸合。
*/
void setAllHardwareIdle() {
  disableAllReferenceRanges();
  setDischargeMos(false);
  setEsrPulseHighZ();
  setRelaysIdle();
  // 不在这里重设 REF/SENSE 的 pinMode。
  // 原因：GPIO32/GPIO35 还会被 MCPWM Capture 通过 GPIO matrix 绑定为捕获输入；
  // 如果每次进入安全态都 pinMode(INPUT)，可能把已经配置好的 MCPWM 输入映射冲掉。
  // 真正需要普通数字输入诊断时，诊断函数会自己 pinMode；正式相位采样前也会重新绑定 MCPWM。
}

/*
  关闭全部参考电阻支路。
  输入：无。
  输出：无。
  核心逻辑：
  - 分压测量要求“一次只启用一个 Rref”。
  - 任何两个 Rref 同时启用都会变成并联参考电阻，公式立刻失效。
*/
void disableAllReferenceRanges() {
  for (uint8_t i = 0; i < sizeof(REFERENCE_PINS) / sizeof(REFERENCE_PINS[0]); i++) {
    setReferenceHighZ(REFERENCE_PINS[i]);
  }
}

/*
  启用一个参考电阻档位。
  输入：range，要启用的参考档。
  输出：无。
  核心逻辑：
  - 先把所有参考支路关掉。
  - 再把选中的 GPIO 输出 HIGH，让 3.3V 经过对应 Rref 到 TEST_X。
  - 等待一小段时间，让 TEST_X 电压稳定后再读 ADC。
*/
void enableReferenceRange(const RefRange &range) {
  disableAllReferenceRanges();
  digitalWrite(range.pin, HIGH);
  pinMode(range.pin, OUTPUT);
  delay(REFERENCE_SETTLE_MS);
}

/*
  立即启用一个参考电阻档位，不做稳定等待。
  输入：range，要启用的参考档。
  输出：无。
  核心逻辑：
  - 普通电阻测量需要等待 TEST_X 稳定，所以使用 enableReferenceRange()。
  - RC 电容测量正好相反：我们要从 GPIO 输出 HIGH 的瞬间开始计时。
  - 如果这里错误地等待 80ms，100nF～1uF 这类电容会在计时前已经充了一大截，
    最终电容值会严重偏小，甚至看起来像“瞬间充满”。
*/
void enableReferenceRangeNoSettle(const RefRange &range) {
  disableAllReferenceRanges();
  digitalWrite(range.pin, HIGH);
  pinMode(range.pin, OUTPUT);
}

/*
  控制 TEST_X 放电 MOS。
  输入：enabled，true 表示打开 MOS 放电，false 表示关闭 MOS。
  输出：无。
  核心逻辑：
  - 正式原理图里 GPIO16 接 NMOS 栅极，栅极还有 100k 下拉。
  - HIGH 会让 NMOS 导通，把 TEST_X 拉到 GND；LOW 关闭 NMOS。
*/
void setDischargeMos(bool enabled) {
  pinMode(PIN_DISCHARGE_MOS, OUTPUT);
  digitalWrite(PIN_DISCHARGE_MOS, enabled ? HIGH : LOW);
}

/*
  让 ESR 脉冲脚进入高阻态。
  输入：无。
  输出：无。
  核心逻辑：
  - GPIO17 通过 220Ω 连到 TEST_X。
  - 当前还没调 ESR，不应该让它默认输出 HIGH 或 LOW 干扰测量。
*/
void setEsrPulseHighZ() {
  pinMode(PIN_ESR_PULSE, INPUT);
  digitalWrite(PIN_ESR_PULSE, LOW);
}

/*
  设置 ESR 脉冲脚电平。
  输入：highLevel，true 输出 HIGH，false 输出 LOW。
  输出：无。
  核心逻辑：
  - 只有 ESR 趋势测试期间才调用本函数。
  - 测完必须回到 setEsrPulseHighZ()，避免 220Ω 支路长期影响 TEST_X。
*/
void setEsrPulseLevel(bool highLevel) {
  pinMode(PIN_ESR_PULSE, OUTPUT);
  digitalWrite(PIN_ESR_PULSE, highLevel ? HIGH : LOW);
}

/*
  让继电器控制脚进入空闲态。
  输入：无。
  输出：无。
  核心逻辑：
  - 现在要正式测试 LC 支路，继电器必须有明确的输出空闲态。
  - 触发极性集中放在 config.h 的 RELAY_ACTIVE_LEVEL / RELAY_IDLE_LEVEL。
  - 空闲态会同时释放 Cref 和 Lref，避免两个标准件同时并入 TEST_X。
*/
void setRelaysIdle() {
  if (RELAY_IDLE_AS_HIGH_Z) {
    pinMode(PIN_RELAY_CREF, INPUT);
    digitalWrite(PIN_RELAY_CREF, LOW);
    pinMode(PIN_RELAY_LREF, INPUT);
    digitalWrite(PIN_RELAY_LREF, LOW);
    return;
  }

  pinMode(PIN_RELAY_CREF, OUTPUT);
  digitalWrite(PIN_RELAY_CREF, RELAY_IDLE_LEVEL);
  pinMode(PIN_RELAY_LREF, OUTPUT);
  digitalWrite(PIN_RELAY_LREF, RELAY_IDLE_LEVEL);
}

/*
  控制 Cref 继电器。
  输入：enabled，true 吸合 Cref，false 释放 Cref。
  输出：无。
  核心逻辑：
  - Cref 用于“测电感”：未知电感 + 100nF 标准电容形成 LC。
  - 吸合 Cref 前先释放 Lref，禁止两个 LC 标准件同时接入。
*/
void setCrefRelay(bool enabled) {
  pinMode(PIN_RELAY_CREF, OUTPUT);
  pinMode(PIN_RELAY_LREF, OUTPUT);
  if (enabled) {
    digitalWrite(PIN_RELAY_LREF, RELAY_IDLE_LEVEL);
    digitalWrite(PIN_RELAY_CREF, RELAY_ACTIVE_LEVEL);
  } else {
    setRelaysIdle();
  }
}

/*
  控制 Lref 继电器。
  输入：enabled，true 吸合 Lref，false 释放 Lref。
  输出：无。
  核心逻辑：
  - Lref 用于“测小电容”：未知小电容 + 1mH 标准电感形成 LC。
  - 吸合 Lref 前先释放 Cref，禁止两个 LC 标准件同时接入。
*/
void setLrefRelay(bool enabled) {
  pinMode(PIN_RELAY_CREF, OUTPUT);
  pinMode(PIN_RELAY_LREF, OUTPUT);
  if (enabled) {
    digitalWrite(PIN_RELAY_CREF, RELAY_IDLE_LEVEL);
    digitalWrite(PIN_RELAY_LREF, RELAY_ACTIVE_LEVEL);
  } else {
    setRelaysIdle();
  }
}

/*
  初始化 LC 频率输入脚。
  输入：无。
  输出：无。
  核心逻辑：
  - LM393 输出应上拉到 3.3V 后接 GPIO32。
  - 这里保持普通输入，不启用内部上拉，避免影响外部比较器输出。
*/
void setLcFrequencyInputIdle() {
  pinMode(PIN_PHASE_REF_CAPTURE, INPUT);
  pinMode(PIN_PHASE_SENSE_CAPTURE, INPUT);
}

/*
  打印当前正式原理图引脚表。
  输入：无。
  输出：串口文本。
*/
void printHardwarePinMap() {
  Serial.println(F("Pin map from current schematic:"));
  Serial.println(F("  GPIO34 -> ADC TEST_X input, through 1k protection resistor"));
  Serial.println(F("  GPIO25 -> 1M reference to TEST_X"));
  Serial.println(F("  GPIO26 -> 100k reference to TEST_X / RC charge"));
  Serial.println(F("  GPIO27 -> 10k reference to TEST_X"));
  Serial.println(F("  GPIO14 -> 1k reference to TEST_X"));
  Serial.println(F("  GPIO16 -> discharge NMOS gate, HIGH discharges TEST_X"));
  Serial.println(F("  GPIO17 -> ESR pulse through 220 ohm, currently idle high-Z"));
  Serial.print(F("  GPIO"));
  Serial.print(PIN_RELAY_CREF);
  Serial.println(F(" -> relay Cref control, active level configured in config.h"));
  Serial.print(F("  GPIO"));
  Serial.print(PIN_RELAY_LREF);
  Serial.println(F(" -> relay Lref control, active level configured in config.h"));
  Serial.println(F("  GPIO23 -> AD9833 DAT / SDATA"));
  Serial.println(F("  GPIO5 -> AD9833 CLK / SCLK"));
  Serial.println(F("  GPIO13 -> AD9833 FSY / FSYNC"));
  Serial.println(F("  GPIO4 -> AD9833 PGA_CS / digital potentiometer CS"));
  Serial.println(F("  GPIO32 -> 74HC14 REF_CAPTURE, AD9833 PGA_OUT phase"));
  Serial.println(F("  GPIO35 -> 74HC14 SENSE_CAPTURE, TEST_X phase"));
}
