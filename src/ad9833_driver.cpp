#include "ad9833_driver.h"
#include "config.h"

/*
  文件作用：
  - 通过软件 SPI 控制 AD9833。
  - AD9833 的 FSYNC 类似片选：FSYNC 拉低后写 16 位，写完拉高。
  - 本项目只使用正弦波输出，因此控制字保持 B28=1、OPBITEN=0、MODE=0。
  - 代码写得略啰嗦，是为了让每一步硬件动作都能对应到数据手册里的串行时序。
*/

constexpr uint16_t AD9833_CTRL_B28 = 0x2000;
constexpr uint16_t AD9833_CTRL_RESET = 0x0100;
constexpr uint16_t AD9833_FREQ0_WRITE = 0x4000;
constexpr uint16_t AD9833_PHASE0_WRITE = 0xC000;

static float currentAd9833FrequencyHz = 0.0f;
static bool ad9833Initialized = false;

/*
  产生一个软件 SPI 时钟脉冲。
  输入：无。
  输出：无。
  核心逻辑：
  - AD9833 模块速度要求不高，bring-up 阶段用微秒级延时更稳。
  - 时钟空闲保持 HIGH，写每一位时先放好 DATA，再拉 LOW/HIGH 完成一次采样。
*/
static void pulseAd9833Clock() {
  digitalWrite(PIN_AD9833_CLK, LOW);
  delayMicroseconds(1);
  digitalWrite(PIN_AD9833_CLK, HIGH);
  delayMicroseconds(1);
}

/*
  向 AD9833 写一个 16 位控制字。
  输入：
  - word：要发送的 16 位数据，最高位先发。
  输出：无。
  核心逻辑：
  - FSYNC 拉低表示一帧开始。
  - 从 bit15 到 bit0 依次输出到 SDATA。
  - 每一位用一次 SCLK 脉冲送入 AD9833。
*/
static void writeAd9833Word(uint16_t word) {
  digitalWrite(PIN_AD9833_FSYNC, LOW);
  delayMicroseconds(1);

  for (int8_t bit = 15; bit >= 0; bit--) {
    const bool high = (word & (1U << bit)) != 0;
    digitalWrite(PIN_AD9833_DATA, high ? HIGH : LOW);
    pulseAd9833Clock();
  }

  digitalWrite(PIN_AD9833_FSYNC, HIGH);
  delayMicroseconds(1);
}

/*
  通过 AD9833 模块上的 PGA_CS 写一个 MCP41010 风格的 8 位电位器值。
  输入：
  - value：0~255，数值越大通常表示输出幅度越大。
  输出：无。
  核心逻辑：
  - 你去年 signal-gen 项目里使用的是 MCP_POT / MCP41010，因此这里按 MCP41010 常见命令 0x11 写入。
  - 如果当前 AD9833 模块没有这个数字电位器，GPIO4 拉低/拉高不会影响 AD9833 本体。
*/
void ad9833SetPgaRaw(uint8_t value) {
  const uint16_t command = 0x1100 | value;

  digitalWrite(PIN_AD9833_PGA_CS, LOW);
  delayMicroseconds(1);

  for (int8_t bit = 15; bit >= 0; bit--) {
    const bool high = (command & (1U << bit)) != 0;
    digitalWrite(PIN_AD9833_DATA, high ? HIGH : LOW);
    pulseAd9833Clock();
  }

  digitalWrite(PIN_AD9833_PGA_CS, HIGH);
  delayMicroseconds(1);
}

/*
  初始化 AD9833 控制引脚并输出一个默认 10kHz 正弦。
  输入：无。
  输出：无。
  核心逻辑：
  - 先把两个片选都释放为 HIGH。
  - 再给 PGA 一个较大输出值，尽量让 74HC14 能稳定翻转。
  - 最后设置 AD9833 频率。
*/
void initializeAd9833Driver() {
  pinMode(PIN_AD9833_DATA, OUTPUT);
  pinMode(PIN_AD9833_CLK, OUTPUT);
  pinMode(PIN_AD9833_FSYNC, OUTPUT);
  pinMode(PIN_AD9833_PGA_CS, OUTPUT);

  digitalWrite(PIN_AD9833_DATA, LOW);
  digitalWrite(PIN_AD9833_CLK, HIGH);
  digitalWrite(PIN_AD9833_FSYNC, HIGH);
  digitalWrite(PIN_AD9833_PGA_CS, HIGH);

  ad9833SetPgaRaw(255);
  ad9833SetSineFrequency(PHASE_BRINGUP_TEST_HZ);
  ad9833Initialized = true;
}

/*
  设置 AD9833 输出正弦频率。
  输入：
  - frequencyHz：目标频率，单位 Hz。
  输出：无。
  核心逻辑：
  - AD9833 的频率字是 28 位：freqWord = frequency * 2^28 / MCLK。
  - 写频率时先让芯片进入 RESET，避免半写入时输出跳变。
  - 然后写 FREQ0 的低 14 位、高 14 位，再写 PHASE0=0，最后退出 RESET。
*/
void ad9833SetSineFrequency(float frequencyHz) {
  if (frequencyHz < 0.1f) {
    frequencyHz = 0.1f;
  }

  const double scale = 268435456.0 / static_cast<double>(AD9833_MCLK_HZ);
  uint32_t frequencyWord = static_cast<uint32_t>(static_cast<double>(frequencyHz) * scale + 0.5);
  frequencyWord &= 0x0FFFFFFFUL;

  const uint16_t low14 = frequencyWord & 0x3FFF;
  const uint16_t high14 = (frequencyWord >> 14) & 0x3FFF;

  writeAd9833Word(AD9833_CTRL_B28 | AD9833_CTRL_RESET);
  writeAd9833Word(AD9833_FREQ0_WRITE | low14);
  writeAd9833Word(AD9833_FREQ0_WRITE | high14);
  writeAd9833Word(AD9833_PHASE0_WRITE);
  writeAd9833Word(AD9833_CTRL_B28);

  currentAd9833FrequencyHz = frequencyHz;
}

/*
  关闭 AD9833 输出。
  输入：无。
  输出：无。
  核心逻辑：
  - 通过 RESET 位让输出停在复位状态。
  - 当前 bring-up 默认不在每次测量结束后关闭，因为 REF/SENSE 调试需要持续看波形。
*/
void ad9833DisableOutput() {
  writeAd9833Word(AD9833_CTRL_B28 | AD9833_CTRL_RESET);
  currentAd9833FrequencyHz = 0.0f;
}

/*
  打印 AD9833 当前固件侧状态。
  输入：无。
  输出：串口文本。
*/
void printAd9833Status() {
  Serial.print(F("ad9833_status | initialized="));
  Serial.print(ad9833Initialized ? F("true") : F("false"));
  Serial.print(F(" | frequency="));
  Serial.print(currentAd9833FrequencyHz, 2);
  Serial.print(F("Hz | data_gpio="));
  Serial.print(PIN_AD9833_DATA);
  Serial.print(F(" | clk_gpio="));
  Serial.print(PIN_AD9833_CLK);
  Serial.print(F(" | fsync_gpio="));
  Serial.print(PIN_AD9833_FSYNC);
  Serial.print(F(" | pga_cs_gpio="));
  Serial.println(PIN_AD9833_PGA_CS);
}
