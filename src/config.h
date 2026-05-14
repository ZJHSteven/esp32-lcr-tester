#pragma once

#include <Arduino.h>

/*
  文件作用：
  - 本文件集中保存“正式原理图”里所有会被固件使用的硬件配置。
  - 这样做的好处是：后面如果某根线在面包板上改到别的 GPIO，
    只需要先来这里改一个常量，不需要在多个 .cpp 文件里到处找。
  - 本项目当前处于 bring-up 阶段，配置值会频繁跟着真实接线校准；
    因此把引脚、参考电阻、阈值都集中放在这里，最容易复查。
*/

// =========================
// 一、TEST_X 与慢速测量引脚
// =========================

// GPIO34 是 ESP32 的 ADC1 输入脚之一，只能输入，不能输出；正式原理图把它接到 TEST_X。
constexpr uint8_t PIN_ADC_TEST_X = 34;

// 四个参考电阻支路：GPIO 输出 HIGH 时，通过对应参考电阻把 TEST_X 拉向 3.3V。
constexpr uint8_t PIN_R_1M = 25;
constexpr uint8_t PIN_R_100K = 26;
constexpr uint8_t PIN_R_10K = 27;
constexpr uint8_t PIN_R_1K = 14;

// =========================
// 二、正式原理图新增控制引脚
// =========================

// GPIO16 控制放电 NMOS。HIGH 表示打开 NMOS，把 TEST_X 快速拉到 GND；LOW 表示关闭放电。
constexpr uint8_t PIN_DISCHARGE_MOS = 16;

// GPIO17 通过 220Ω 接到 TEST_X，用于后续 ESR 趋势脉冲；当前 bring-up 默认保持高阻。
constexpr uint8_t PIN_ESR_PULSE = 17;

// GPIO18 / GPIO19 控制 5V 四路继电器模块的两个输入，用于接入 Cref / Lref。
// 重要实测结论：
// - 串口发送 t 时，代码先触发“Cref 逻辑通道”，但用户用蜂鸣档观察到物理 CH2 先闭合。
// - 用户又确认 1mH 标准电感 Lref 接在物理 CH2 的 NO2/COM2 上。
// - 因此逻辑上 Lref 必须绑定到 GPIO18，Cref 绑定到 GPIO19；否则软件测小电容/敲钟时会吸合错通道。
// 当前开路、电阻、电容调试阶段不吸合继电器，避免把 LC 支路误并到 TEST_X。
constexpr uint8_t PIN_RELAY_CREF = 19;
constexpr uint8_t PIN_RELAY_LREF = 18;

// 旧方案里 GPIO32 接 LM393 整形后的 LC 方波输出；新方案里 GPIO32 改为 74HC14 的 REF_CAPTURE。
// REF_CAPTURE 用来看 AD9833 PGA_OUT 原始激励的相位。它必须是 3.3V 方波，不能直接接 5V。
constexpr uint8_t PIN_PHASE_REF_CAPTURE = 32;

// 新方案里 GPIO35 接 74HC14 的 SENSE_CAPTURE，用来看 TEST_X 经过 LC 网络后的相位。
// GPIO35 是 ESP32 的输入专用脚，正好适合接 74HC14 推挽输出。
constexpr uint8_t PIN_PHASE_SENSE_CAPTURE = 35;

// 为了不让旧诊断代码大面积改名，这里保留旧名字作为 REF_CAPTURE 的别名。
// 注意：后续看到 PIN_LC_FREQ_INPUT 时，应理解为“当前数字捕获输入 GPIO32”，不是旧 PCNT 方案。
constexpr uint8_t PIN_LC_FREQ_INPUT = PIN_PHASE_REF_CAPTURE;

// OLED 使用最终方案文档中的 I2C 引脚。ESP32 DevKit 常用 GPIO21=SDA、GPIO22=SCL。
constexpr uint8_t PIN_I2C_SDA = 21;
constexpr uint8_t PIN_I2C_SCL = 22;

// 当前计划使用 0.96 寸 I2C SSD1306 OLED，常见地址为 0x3C，少数模块是 0x3D。
constexpr uint8_t OLED_I2C_ADDRESS_PRIMARY = 0x3C;
constexpr uint8_t OLED_I2C_ADDRESS_SECONDARY = 0x3D;
constexpr uint8_t OLED_WIDTH = 128;
constexpr uint8_t OLED_HEIGHT = 64;

// =========================
// 二点五、AD9833 扫频相位法引脚
// =========================

// AD9833 模块软件 SPI 引脚。这里沿用用户实物接线：DAT=23、CLK=5、FSY=13。
// 使用软件 SPI 的原因是：当前 bring-up 只需要稳定写寄存器，不需要高速批量传输；
// 同时软件 SPI 更容易和模块上的 PGA/数字电位器片选分开控制。
constexpr uint8_t PIN_AD9833_DATA = 23;
constexpr uint8_t PIN_AD9833_CLK = 5;
constexpr uint8_t PIN_AD9833_FSYNC = 13;

// 某些 AD9833 模块把输出幅度控制接到 MCP41010 这类数字电位器，板上会额外标一个 CS。
// 如果实物 CS 确实接到 GPIO4，固件会在初始化时把 PGA 档位写到较大输出；
// 如果当前模块没有这个器件，这个脚保持高电平片选释放，不影响 AD9833 主输出。
constexpr uint8_t PIN_AD9833_PGA_CS = 4;

// AD9833 常见模块使用 25MHz 晶振。频率控制字按 freq * 2^28 / MCLK 计算。
constexpr uint32_t AD9833_MCLK_HZ = 25000000UL;

// 相位链路第一轮开路自检频率。10kHz 对面包板、74HC14 和串口日志都比较友好。
constexpr float PHASE_BRINGUP_TEST_HZ = 10000.0f;

// MCPWM Capture 输入预分频。经典 ESP32 的捕获计数器通常来自 80MHz APB。
// 高频扫频时不能每个边沿都进中断；64 表示每 64 个上升沿捕获一次，CPU 压力明显下降。
constexpr uint32_t PHASE_CAPTURE_PRESCALE = 64;

// 捕获计时基准。当前 PlatformIO espressif32 6.x / Arduino-ESP32 2.x 使用的旧 MCPWM API
// 文档说明 capture timer 使用 APB 时钟，ESP32 常见为 80MHz。
constexpr float PHASE_CAPTURE_CLOCK_HZ = 80000000.0f;

// 每个扫频点等待 AD9833 输出和 LC 网络稳定的时间。先取 6ms，方便开路 bring-up 稳定读数。
constexpr uint16_t PHASE_SETTLE_MS = 6;

// 每个扫频点采集窗口。窗口越长相位平均越稳定，但扫频越慢；第一版先保守取 80ms。
constexpr uint16_t PHASE_SAMPLE_WINDOW_MS = 80;

// 相位捕获至少需要几次 REF/SENSE 捕获事件，低于这个值说明 74HC14 或 AD9833 链路还没跑起来。
constexpr uint16_t PHASE_MIN_CAPTURE_EVENTS = 4;

// 低于这个频率的捕获结果暂时不作为 LC 扫频结果，避免把低速毛刺当成有效相位。
constexpr float PHASE_MIN_VALID_FREQUENCY_HZ = 100.0f;

// 继电器模块触发极性。多数 5V 模块是低电平触发；如果实物测试发现相反，只改这里。
constexpr bool RELAY_ACTIVE_LEVEL = LOW;
constexpr bool RELAY_IDLE_LEVEL = !RELAY_ACTIVE_LEVEL;

// bring-up 阶段继电器默认高阻，不长期输出“空闲电平”。
// 原因：实测发现未确认触发极性时，持续驱动 IN1/IN2 可能让继电器误吸合并把 TEST_X 拉低。
constexpr bool RELAY_IDLE_AS_HIGH_Z = true;

// =========================
// 三、参考电阻标称值
// =========================

// 注意：这些是标称值。等你用万用表量到实际阻值后，应把这里改成实测值，精度会明显更好。
constexpr float R_1M_OHM = 1000000.0f;
constexpr float R_100K_OHM = 100000.0f;
constexpr float R_10K_OHM = 10000.0f;
constexpr float R_1K_OHM = 1000.0f;

// =========================
// 三点五、LC 标准件与 ESR 参数
// =========================

// 测电感时，继电器把 100nF 标准电容 Cref 接到 TEST_X。
constexpr float LC_CREF_FARAD = 100e-9f;

// 测小电容时，继电器把 1mH 标准电感 Lref 接到 TEST_X。
constexpr float LC_LREF_HENRY = 1e-3f;

// LC 计频窗口。200ms 是一个折中：足够快，也能在 5kHz~159kHz 范围给出较稳定计数。
constexpr uint16_t LC_GATE_TIME_MS = 200;

// 低于这个频率视为没有稳定振荡，避免把噪声当成电感/小电容。
constexpr float LC_MIN_VALID_FREQUENCY_HZ = 100.0f;

// ESR 趋势脉冲宽度。太长会把电容充起来，太短 ESP32 ADC 抓不到明显变化。
constexpr uint16_t ESR_PULSE_US = 250;

// ESR 趋势分级阈值，单位 mV。第一版是趋势显示，后续要用已知 ESR 样品校准。
constexpr uint16_t ESR_LOW_LIMIT_MV = 80;
constexpr uint16_t ESR_HIGH_LIMIT_MV = 220;

// =========================
// 四、ADC 与测量阈值
// =========================

// ESP32 GPIO 高电平第一版按 3.3V 处理；后续可以加入“实测 VCC 校准”。
constexpr float GPIO_HIGH_MV = 3300.0f;

// RC 电容测量用的是 analogReadMilliVolts() 的“校准毫伏值”来判断到达阈值。
// 当前实物开路/高电平时，ESP32 ADC 校准读数稳定在约 3113mV，而不是理论 3300mV。
// 这个值只作为上电默认值；正式测量前可以在 TEST_X 空接时发送串口命令 v 重新校准。
constexpr float DEFAULT_RC_ADC_FULL_SCALE_MV = 3113.0f;

// Arduino-ESP32 12 位 ADC raw 范围是 0~4095；raw 只做调试观察，不作为最终精密电压。
constexpr float ADC_RAW_FULL_SCALE = 4095.0f;

// 普通电阻测量做多次平均，降低面包板接触不稳、电源纹波和 ADC 抖动。
constexpr uint16_t ADC_AVERAGE_SAMPLE_COUNT = 128;

// 电阻测量采样间隔。间隔太小会更抖，太大则串口反馈慢。
constexpr uint16_t ADC_AVERAGE_SAMPLE_DELAY_MS = 2;

// 切换参考支路后等待 TEST_X 节点稳定。电阻很快，但面包板和 ADC 输入仍留一点余量。
constexpr uint16_t REFERENCE_SETTLE_MS = 80;

// 150mV 以下的 ADC 读数不要当成精密结果，通常意味着短路、阻值太低或档位太大。
constexpr float ADC_LOW_CONFIDENCE_MV = 150.0f;

// 开路时 TEST_X 会被参考电阻拉到接近高电平。ESP32 ADC 11dB 档高端可能不到理论 3300mV，
// 所以这里不要写 0.98 这种过严阈值，避免开路被误判为“大电阻有效值”。
constexpr float OPEN_DETECT_MV = 2850.0f;

// 自动电阻分档：低于约 2kΩ 用 1k 档，高于约 2kΩ 再切到 10k 档。
constexpr float AUTO_RANGE_SPLIT_OHM = 2000.0f;

// =========================
// 五、电容 RC 测量参数
// =========================

// RC 充电到最终电压的 63.2% 时，t ≈ R * C，这是最容易解释也最稳定的时间点。
constexpr float RC_TARGET_RATIO = 0.632f;

// GPIO16 自动放电时长。大电容越大，放电需要越久；第一版取 1500ms，便于安全起步。
constexpr uint16_t CAP_AUTO_DISCHARGE_MS = 1500;

// 放电后如果 TEST_X 仍高于这个值，说明电容可能没放干净、接线异常或 MOS 没接对。
constexpr float CAP_DISCHARGED_LIMIT_MV = 150.0f;

// 100kΩ 充 100uF 的时间常数约 10s；35s 超时能覆盖较大的演示电容。
constexpr uint32_t CAP_RC_TIMEOUT_US = 35000000UL;

// 自动识别里的 RC 探测不能用完整 35s，否则开路/异常状态会卡太久。
constexpr uint32_t CAP_RC_PROBE_TIMEOUT_US = 3000000UL;

// 自动识别的 3 秒 RC 探测如果没有到达 63.2% 目标电压，但电压已经比放电后明显升高，
// 就说明 TEST_X 上大概率接着一个“大电容正在慢慢充电”。
// 例如 100uF + 100kΩ 的时间常数约 10s，3 秒时只会升到 0.8V 左右，达不到 2.085V 目标；
// 这种情况不能直接转去 LC，否则会听到继电器吸合声，还会把大电容误判成 OPEN。
constexpr uint16_t CAP_RC_PROBE_SLOW_RISE_MV = 300;

// 自动识别接受的最小 RC 电容值。100nF~110nF 实测 RC 曲线可用，结果约 0.102uF。
// 低于这个值时，RC 时间太短，更容易被寄生电容和采样延迟污染，应交给 LC 小电容路线。
constexpr float CAP_RC_AUTO_MIN_VALID_UF = 0.05f;

// =========================
// 六、主循环节奏
// =========================

// 自动打印电阻测量的间隔。bring-up 阶段 1 秒一次，便于插拔元件观察变化。
constexpr uint32_t AUTO_RESISTANCE_PERIOD_MS = 1000;

// =========================
// 七、Web 调试配置
// =========================

// 如果没有提供本地 WiFi 凭据，ESP32 会启动 AP 兜底，电脑/手机可连这个热点访问 192.168.4.1。
constexpr const char *FALLBACK_AP_SSID = "ESP32-LCR-Tester";
constexpr const char *FALLBACK_AP_PASSWORD = "12345678";
