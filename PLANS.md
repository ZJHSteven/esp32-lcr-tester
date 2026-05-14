# ExecPlan：正式原理图接线后的模块化固件重写

## 目标
- 按 `docs/屏幕截图 2026-05-14 224347.png` 中的正式原理图进行固件 bring-up。
- 旧 `main.cpp` 临时实验代码完全废弃，不继续在单文件里追加逻辑。
- 新固件按模块拆分：硬件引脚/安全态、ADC 采样、参考电阻测量、RC 电容测量、串口命令、主循环调度。
- 上电后先保证所有会主动影响 `TEST_X` 的支路处于安全空闲态。
- 当前 `TEST_X` 什么都不接，先完成开路自检，再进入电阻、电容、继电器/LC 支路调试。

## 当前计划
- [x] 复核最终技术方案文档和正式原理图截图。
- [x] 确认当前起点：`TEST_X` 开路，没有接待测元件。
- [x] 删除旧单文件固件结构，改成模块化源码。
- [x] 在硬件模块中补齐正式原理图控制脚：放电 MOS、ESR 脉冲、Cref/Lref 继电器。
- [x] 上电默认关闭所有参考电阻、放电 MOS、ESR 脉冲和继电器，避免误驱动 `TEST_X`。
- [x] 在诊断模块中增加开路自检命令，逐档验证 `TEST_X` 开路时不会被短路或异常拉低。
- [x] 在测量模块中重写电阻分档测量，适配 ESP32 ADC 11dB 档开路时可能接近 3.1V 上限的现实。
- [x] 在电容模块中优先使用 GPIO16 自动放电，再用 GPIO26/100kΩ 做 RC 充电。
- [x] 构建固件，确保语法和依赖通过。
- [x] 上传到已连接 ESP32。
- [x] 串口监视器先验证开路自检，再决定下一步接 1k/10k 电阻或电容。

## 本轮开路自检结果
- 构建命令：`%USERPROFILE%\.platformio\penv\Scripts\pio.exe run`，结果通过。
- 上传命令：`%USERPROFILE%\.platformio\penv\Scripts\pio.exe run -t upload --upload-port COM8`，结果通过。
- 串口开路命令：`o`。
- `R1M`：`raw=3972`，`mv_cal=3051mV`，状态 `open_or_above_range`。
- `R100K`：`raw=4095`，`mv_cal=3113mV`，状态 `open_or_above_range`。
- `R10K`：`raw=4095`，`mv_cal=3113mV`，状态 `open_or_above_range`。
- `R1K`：`raw=4095`，`mv_cal=3113mV`，状态 `open_or_above_range`。
- 结论：当前 `TEST_X` 开路状态正常，没有看到短路、放电 MOS 误导通、继电器误接入或参考支路异常拉低。

## 验收标准
- `pio run` 构建通过。
- `pio run -t upload` 上传通过。
- 串口帮助信息能明确显示正式原理图引脚分工和当前命令。
- 上电默认安全：所有参考电阻支路高阻，放电 MOS 关闭，ESR 脉冲脚高阻，继电器释放。
- 当前 `TEST_X` 开路时，开路自检应显示各参考档接近高电平/ADC 上限，而不是低压短路。
- 接入电阻后，1kΩ / 10kΩ 分档测量仍能正常输出阻值和状态。
- 接入电容后，GPIO16 自动放电 + GPIO26/100kΩ RC 充电测试能给出结果或明确错误状态。

## 模块边界
- `config.h`：集中保存引脚、参考电阻、ADC 参数和阈值。
- `hardware_control.h/.cpp`：负责所有 GPIO 的安全空闲态、参考支路、放电 MOS、ESR 脉冲、继电器。
- `adc_reader.h/.cpp`：只负责读取 `TEST_X` 电压，不参与业务判断。
- `measure_resistor.h/.cpp`：只负责电阻分压测量、开路自检、自动分档。
- `measure_capacitor.h/.cpp`：只负责放电和 RC 充电测电容。
- `serial_console.h/.cpp`：只负责串口命令解析和帮助信息。
- `main.cpp`：只负责 Arduino `setup()` / `loop()` 调度。

## 已完成历史记录
- 串口设备：`COM8`，PlatformIO 识别为 CH340 USB-SERIAL。
- 烧录芯片：ESP32-D0WD-V3 revision v3.1，上传日志显示 `VRef calibration in efuse`。
- 10kΩ 参考 + 10kΩ 待测时：`Vx` 约 1047~1050mV，`Vx/Vopen` 约 0.5057~0.5071，`Rx` 约 10.23kΩ~10.29kΩ。
- 当前接线：GPIO14 + 1kΩ 参考档，DUT 为 220Ω。
- 串口结果：`mv_cal≈617~618mV`，`Rx≈230.0~230.4Ω`，自动分档决策为 `use_R1K`。
- 结论：220Ω 低阻端从 10kΩ 档的明显失真恢复到约 +4.5% 误差，证明 1kΩ 低阻档方向正确。

## 当前分档决策
- 100Ω～2kΩ：GPIO14 + 1kΩ 参考电阻。
- 2kΩ～10kΩ：GPIO27 + 10kΩ 参考电阻。
- 1μF～100μF：GPIO16 自动放电，GPIO26 + 100kΩ 参考电阻做 RC 充电。
- GPIO25 + 1MΩ：保留给开路/高阻轻探测和后续自动识别。
- GPIO18/GPIO19：只在 LC 支路调试阶段吸合继电器，默认保持释放。
