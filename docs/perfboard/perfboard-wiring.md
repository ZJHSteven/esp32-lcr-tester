# 74x31 洞洞板第一版布局说明

## 使用方式

1. 先看 `perfboard-layout-top.svg`，按顶面坐标插元件和模块排针。
2. 再看 `perfboard-layout-bottom.svg`，按底面视角焊母线、短线和飞线。
3. 焊完不要直接上电，先用万用表按本文件的“按网络分组孔位”逐项蜂鸣检查。
4. 本图是第一版施工布局，默认采用插件电阻、排针、端子、LM393 DIP8 或 SOP8 转 DIP 转接板、AO3400A SOT23 转接板。若你手头是裸 0603/SOP/VSSOP，建议先焊到转接板再上洞洞板。

## 关键施工原则

- 一个孔原则上只放一个元件脚或一根线头。
- `TEST_X` 是敏感模拟节点，走线尽量短，和继电器、5V 线保持距离。
- `GND` 先焊底面主母线，再把所有地线支路接到母线。
- `5V_RELAY_MODULE` 只给继电器模块 DC+，不能接到 `TEST_X`。
- 继电器触点端只用 COM/NO，NC 孔保留空着。
- U3 ADS1115 当前是可选模块区；若暂时不用 ADS1115，可以先不焊 U3 及其支线。

## 走线清单

| 网络 | 施工类型 | 孔位路径 | 说明 |
| --- | --- | --- | --- |
| GND | 母线/焊锡桥 | X02-Y28 -> X72-Y28 | 底面裸铜线/焊锡桥：全板主地线 |
| 3V3 | 母线/焊锡桥 | X19-Y03 -> X60-Y03 | 底面 3.3V 母线，远离 TEST_X |
| 5V_RELAY_MODULE | 飞线/短线 | X04-Y07 -> X65-Y10 -> X69-Y10 | 绝缘飞线：只给继电器模块 DC+，不要接入 TEST_X |
| 3V3 | 飞线/短线 | X17-Y08 -> X17-Y03 | ESP32 3V3 到 3.3V 母线 |
| GND | 飞线/短线 | X04-Y08 -> X04-Y28 | ESP32 左侧 GND 到主地线 |
| GND | 飞线/短线 | X17-Y07 -> X17-Y28 | ESP32 右侧 GND 到主地线 |
| GND | 飞线/短线 | X17-Y09 -> X17-Y28 | ESP32 右侧第二个 GND 到主地线 |
| TEST_X | 母线/焊锡桥 | X38-Y05 -> X38-Y27 | 中心敏感节点母线，尽量短、少交叉 |
| TEST_X | 飞线/短线 | X38-Y05 -> X48-Y05 | 到 DUT 红夹端 |
| GND | 飞线/短线 | X50-Y05 -> X50-Y28 | DUT 黑夹端到主地线 |
| TEST_X | 飞线/短线 | X36-Y11 -> X38-Y11 | R1 到 TEST_X |
| TEST_X | 飞线/短线 | X36-Y12 -> X38-Y12 | R2 到 TEST_X |
| TEST_X | 飞线/短线 | X36-Y13 -> X38-Y13 | R3 到 TEST_X |
| TEST_X | 飞线/短线 | X36-Y14 -> X38-Y14 | R4 到 TEST_X |
| TEST_X | 飞线/短线 | X36-Y16 -> X38-Y16 | R5 到 TEST_X |
| TEST_X | 飞线/短线 | X33-Y18 -> X38-Y18 | ADC 保护电阻到 TEST_X |
| TEST_X | 飞线/短线 | X45-Y19 -> X38-Y19 | 放电 MOS 漏极到 TEST_X |
| TEST_X | 飞线/短线 | X48-Y13 -> X38-Y13 | LM393 输入到 TEST_X |
| TEST_X | 飞线/短线 | X68-Y17 -> X38-Y17 | CH1 COM 到 TEST_X，建议绝缘飞线 |
| TEST_X | 飞线/短线 | X68-Y24 -> X38-Y24 | CH2 COM 到 TEST_X，建议绝缘飞线 |
| GPIO14_R1K | 飞线/短线 | X04-Y11 -> X23-Y11 | GPIO14 到 R1 |
| GPIO27_R10K | 飞线/短线 | X04-Y12 -> X23-Y12 | GPIO27 到 R2 |
| GPIO26_R100K | 飞线/短线 | X04-Y13 -> X23-Y13 | GPIO26 到 R3 |
| GPIO25_R1M | 飞线/短线 | X04-Y14 -> X23-Y14 | GPIO25 到 R4 |
| GPIO17_ESR_PULSE | 飞线/短线 | X17-Y14 -> X23-Y16 | GPIO17 到 220R |
| GPIO34_ADC_IN | 飞线/短线 | X04-Y18 -> X23-Y18 | GPIO34 到 ADC 保护电阻 |
| GPIO16_DISCHARGE | 飞线/短线 | X17-Y13 -> X41-Y19 | GPIO16 到 MOS 栅极 |
| GPIO16_DISCHARGE | 飞线/短线 | X41-Y19 -> X41-Y23 | 栅极到下拉电阻 |
| GND | 飞线/短线 | X43-Y21 -> X43-Y28 | MOS 源极到地 |
| GND | 飞线/短线 | X41-Y28 -> X41-Y28 | R10 下端接地 |
| GPIO32_LC_FREQ | 飞线/短线 | X04-Y16 -> X48-Y11 | LM393 输出到 GPIO32 |
| GPIO32_LC_FREQ | 飞线/短线 | X48-Y11 -> X50-Y09 | 输出上拉节点 |
| LM393_VREF | 飞线/短线 | X48-Y12 -> X56-Y13 -> X58-Y13 | LM393 参考中点 |
| 3V3 | 飞线/短线 | X56-Y11 -> X56-Y03 | Vref 上臂到 3V3 |
| 3V3 | 飞线/短线 | X55-Y09 -> X55-Y03 | 输出上拉到 3V3 |
| 3V3 | 飞线/短线 | X53-Y11 -> X53-Y03 | LM393 供电到 3V3 |
| GND | 飞线/短线 | X48-Y14 -> X48-Y28 | LM393 GND |
| GND | 飞线/短线 | X53-Y13 -> X53-Y28 | LM393 未用比较器输入按当前原理图接地 |
| GND | 飞线/短线 | X53-Y14 -> X53-Y28 | LM393 未用比较器输入按当前原理图接地 |
| GND | 飞线/短线 | X58-Y28 -> X58-Y28 | Vref 下臂接地 |
| I2C_SDA | 飞线/短线 | X17-Y18 -> X27-Y04 | ESP32 D21 到 OLED SDA |
| I2C_SCL | 飞线/短线 | X17-Y21 -> X26-Y04 | ESP32 D22 到 OLED SCL |
| 3V3 | 飞线/短线 | X25-Y04 -> X25-Y03 | OLED VCC 到 3V3 |
| GND | 飞线/短线 | X24-Y04 -> X24-Y28 | OLED GND |
| I2C_SDA | 飞线/短线 | X27-Y04 -> X22-Y12 | OLED/ADS1115 共 SDA |
| I2C_SCL | 飞线/短线 | X26-Y04 -> X22-Y11 | OLED/ADS1115 共 SCL |
| 3V3 | 飞线/短线 | X22-Y09 -> X22-Y03 | ADS1115 VDD |
| GND | 飞线/短线 | X22-Y10 -> X22-Y28 | ADS1115 GND |
| TEST_X | 飞线/短线 | X32-Y10 -> X38-Y10 | ADS1115 A0 到 TEST_X |
| GND | 飞线/短线 | X32-Y11 -> X32-Y28 | ADS1115 A1 到 GND |
| GND | 飞线/短线 | X32-Y12 -> X32-Y28 | ADS1115 ADDR 到 GND |
| GPIO18_RELAY_CREF_IN1 | 飞线/短线 | X17-Y16 -> X69-Y08 | 继电器 IN1 控制线 |
| GPIO19_RELAY_LREF_IN2 | 飞线/短线 | X17-Y17 -> X69-Y07 | 继电器 IN2 控制线 |
| GND | 飞线/短线 | X69-Y09 -> X69-Y28 | 继电器 DC- 到共地 |
| CREF_RELAYED | 飞线/短线 | X68-Y19 -> X62-Y19 | CH1 NO 到 Cref |
| LREF_RELAYED | 飞线/短线 | X68-Y26 -> X62-Y26 | CH2 NO 到 Lref |
| GND | 飞线/短线 | X61-Y28 -> X63-Y28 | Cref/Lref 共地端分别占相邻孔，再接入 GND 母线 |
| ESP32_EN | 飞线/短线 | X04-Y21 -> X20-Y21 -> X20-Y03 | EN 通过 R11 上拉到 3V3，若开发板已自带可不焊 |

## 按网络分组孔位

### ESP32_EN
- U2.1 EN：X04-Y21
- R11.2 EN：X20-Y21

### GPIO34_ADC_IN
- U2.4 D34：X04-Y18
- R9.1 GPIO34：X23-Y18

### GPIO32_LC_FREQ
- U2.6 D32：X04-Y16
- U4.1 OUT：X48-Y11
- R8.2 OUT/GPIO32：X50-Y09

### GPIO25_R1M
- U2.8 D25：X04-Y14
- R4.1 GPIO25：X23-Y14

### GPIO26_R100K
- U2.9 D26：X04-Y13
- R3.1 GPIO26：X23-Y13

### GPIO27_R10K
- U2.10 D27：X04-Y12
- R2.1 GPIO27：X23-Y12

### GPIO14_R1K
- U2.11 D14：X04-Y11
- R1.1 GPIO14：X23-Y11

### GND
- U2.14 GND：X04-Y08
- U2.19 GND：X17-Y07
- U2.24 GND：X17-Y09
- J2.1 GND：X24-Y04
- U3.GND GND：X22-Y10
- U3.A1 GND：X32-Y11
- U3.ADDR GND：X32-Y12
- Q1.S GND：X43-Y21
- R10.2 GND：X41-Y28
- J1.2 GND：X50-Y05
- U4.4 GND：X48-Y14
- U4.6 GND：X53-Y13
- U4.5 GND：X53-Y14
- R7.2 GND：X58-Y28
- J3.5 DC-/GND：X69-Y09
- C1.2 GND：X61-Y28
- L1.2 GND：X63-Y28

### 5V_RELAY_MODULE
- U2.15 VIN：X04-Y07
- J3.6 DC+/VIN：X69-Y10

### 3V3
- U2.23 3V3：X17-Y08
- J2.2 3V3：X25-Y04
- U3.VDD 3V3：X22-Y09
- R11.1 3V3：X20-Y03
- U4.8 3V3：X53-Y11
- R6.1 3V3：X56-Y11
- R8.1 3V3：X55-Y09

### GPIO16_DISCHARGE
- U2.28 RX2/D16：X17-Y13
- Q1.G GATE：X41-Y19
- R10.1 GATE：X41-Y23

### GPIO17_ESR_PULSE
- U2.29 TX2/D17：X17-Y14
- R5.1 GPIO17：X23-Y16

### GPIO18_RELAY_CREF_IN1
- U2.31 D18：X17-Y16
- J3.4 IN1/GPIO18：X69-Y08

### GPIO19_RELAY_LREF_IN2
- U2.32 D19：X17-Y17
- J3.3 IN2/GPIO19：X69-Y07

### I2C_SDA
- U2.33 D21：X17-Y18
- J2.4 SDA：X27-Y04
- U3.SDA SDA：X22-Y12

### I2C_SCL
- U2.36 D22：X17-Y21
- J2.3 SCL：X26-Y04
- U3.SCL SCL：X22-Y11

### TEST_X
- U3.A0 TEST_X：X32-Y10
- R9.2 TEST_X：X33-Y18
- R1.2 TEST_X：X36-Y11
- R2.2 TEST_X：X36-Y12
- R3.2 TEST_X：X36-Y13
- R4.2 TEST_X：X36-Y14
- R5.2 TEST_X：X36-Y16
- Q1.D TEST_X：X45-Y19
- J1.1 TEST_X：X48-Y05
- U4.3 TEST_X：X48-Y13
- J4.2 COM1/TEST_X：X68-Y17
- J5.2 COM2/TEST_X：X68-Y24

### LM393_VREF
- U4.2 VREF：X48-Y12
- R6.2 VREF：X56-Y13
- R7.1 VREF：X58-Y13

### NC/空
- U4.7 NC：X53-Y12
- J3.1 IN4备用：X69-Y05
- J3.2 IN3备用：X69-Y06
- J4.1 NC1空：X68-Y15
- J5.1 NC2空：X68-Y22

### CREF_RELAYED
- J4.3 NO1/Cref：X68-Y19
- C1.1 CREF_RELAYED：X62-Y19

### LREF_RELAYED
- J5.3 NO2/Lref：X68-Y26
- L1.1 LREF_RELAYED：X62-Y26
