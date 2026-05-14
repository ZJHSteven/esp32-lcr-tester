#include "display_ui.h"
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include "config.h"
#include "records.h"

/*
  文件作用：
  - 实现 0.96 寸 I2C SSD1306 OLED 的本体显示。
  - 本模块只做“显示层”，不直接发起测量；测量结果仍由串口、Web API 或未来按键触发。
  - 这样 OLED 和测量逻辑解耦：OLED 坏了或没接，测量仍然可用。
  - Adafruit_GFX 默认内置字体只支持 ASCII，因此屏幕上使用英文缩写，详细中文解释仍放在串口/README。
*/

static Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
static bool oledReady = false;
static uint8_t activeOledAddress = 0;

/*
  探测某个 I2C 地址是否有设备响应。
  输入：
  - address：7 位 I2C 地址，例如 0x3C。
  输出：
  - true 表示该地址有 ACK 响应。
  核心逻辑：
  - Wire.beginTransmission() 后立刻 endTransmission()，不写入数据，只看总线是否有设备应答。
*/
static bool i2cAddressResponds(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

/*
  选择 OLED I2C 地址。
  输入：无。
  输出：
  - 返回 0x3C 或 0x3D 表示找到常见 SSD1306 地址。
  - 返回 0 表示没有找到 OLED。
*/
static uint8_t detectOledAddress() {
  if (i2cAddressResponds(OLED_I2C_ADDRESS_PRIMARY)) {
    return OLED_I2C_ADDRESS_PRIMARY;
  }
  if (i2cAddressResponds(OLED_I2C_ADDRESS_SECONDARY)) {
    return OLED_I2C_ADDRESS_SECONDARY;
  }
  return 0;
}

/*
  把测量类型缩短成适合 128x64 小屏显示的英文。
  输入：统一测量类型枚举。
  输出：短文本，不需要释放内存。
*/
static const char *shortTypeText(ComponentType type) {
  switch (type) {
    case ComponentType::Open:
      return "OPEN";
    case ComponentType::Short:
      return "SHORT";
    case ComponentType::Resistor:
      return "RES";
    case ComponentType::Capacitor:
      return "CAP";
    case ComponentType::Inductor:
      return "IND";
    case ComponentType::SmallCapacitor:
      return "SCAP";
    default:
      return "UNK";
  }
}

/*
  生成较短的数值字符串。
  输入：
  - result：统一测量结果。
  输出：
  - 类似 "10.421 kohm"、"0.090 uF" 的短文本。
  取舍：
  - OLED 横向只有 128 像素，默认字体一行约 21 个字符，所以这里优先短而可读。
*/
static String compactValueText(const MeasurementResult &result) {
  if (strcmp(result.unit, "ohm") == 0 && result.value >= 1000.0f) {
    return String(result.value / 1000.0f, 3) + " kohm";
  }
  if (strcmp(result.unit, "ohm") == 0) {
    return String(result.value, 1) + " ohm";
  }
  if (result.unit == nullptr || strlen(result.unit) == 0) {
    return String(result.value, 3);
  }
  return String(result.value, 3) + " " + result.unit;
}

/*
  清屏并设置默认文字样式。
  输入/输出：无。
  核心逻辑：
  - 每次重画都从清屏开始，避免旧字符残留。
  - 使用 text size 1，一屏最多显示约 8 行，适合状态面板。
*/
static void beginFrame() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
}

/*
  完成一帧显示。
  输入/输出：无。
*/
static void endFrame() {
  display.display();
}

/*
  初始化 OLED。
  输入：无。
  输出：无；通过串口打印初始化结果。
*/
void initializeDisplayUi() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  activeOledAddress = detectOledAddress();

  if (activeOledAddress == 0) {
    oledReady = false;
    Serial.println(F("oled=not_found | check SDA=GPIO21 SCL=GPIO22 VCC GND address=0x3C/0x3D"));
    return;
  }

  if (!display.begin(SSD1306_SWITCHCAPVCC, activeOledAddress)) {
    oledReady = false;
    Serial.print(F("oled=begin_failed | address=0x"));
    Serial.println(activeOledAddress, HEX);
    return;
  }

  oledReady = true;
  Serial.print(F("oled=ready | address=0x"));
  Serial.println(activeOledAddress, HEX);

  beginFrame();
  display.println(F("ESP32 LCR Tester"));
  display.println(F("OLED ready"));
  display.println(F("Wait WiFi..."));
  endFrame();
}

bool displayUiAvailable() {
  return oledReady;
}

/*
  显示 WiFi/Web 状态。
  输入：
  - mode：STA 或 AP。
  - ip：ESP32 当前 Web API IP。
*/
void displayShowNetworkStatus(const String &mode, const String &ip) {
  if (!oledReady) {
    return;
  }

  beginFrame();
  display.println(F("ESP32 LCR Tester"));
  display.print(F("WiFi: "));
  display.println(mode);
  display.print(F("IP: "));
  display.println(ip);
  display.println();
  display.println(F("Web ready"));
  display.println(F("Use buttons/API"));
  endFrame();
}

/*
  显示最近一次测量结果。
  输入：
  - result：统一测量结果。
*/
void displayShowMeasurementResult(const MeasurementResult &result) {
  if (!oledReady) {
    return;
  }

  beginFrame();
  display.print(F("Type: "));
  display.println(shortTypeText(result.type));
  display.print(F("Val : "));
  display.println(compactValueText(result));
  display.print(F("Stat: "));
  display.println(result.status);
  display.print(F("ESR : "));
  display.println(esrLevelToText(result.esrLevel));
  display.print(F("Freq: "));
  display.print(result.frequencyHz, 1);
  display.println(F("Hz"));
  display.println(F("q/API: last 5"));
  endFrame();
}

/*
  显示最近 5 次记录。
  输入/输出：无，直接从 records 模块读取。
*/
void displayShowRecords() {
  if (!oledReady) {
    return;
  }

  beginFrame();
  display.print(F("Last "));
  display.print(recordsCount());
  display.println(F(" records"));

  for (uint8_t i = 0; i < recordsCount(); i++) {
    const MeasurementResult item = recordsGetNewest(i);
    display.print(i + 1);
    display.print(F(" "));
    display.print(shortTypeText(item.type));
    display.print(F(" "));
    display.println(compactValueText(item));
  }

  endFrame();
}

/*
  串口打印 OLED 状态，方便在屏幕全黑时快速判断是未初始化还是没接线。
*/
void printDisplayStatus() {
  Serial.print(F("oled_status | ready="));
  Serial.print(oledReady ? F("true") : F("false"));
  Serial.print(F(" | address=0x"));
  Serial.println(activeOledAddress, HEX);
}
