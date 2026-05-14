# ExecPlan：按最终方案补齐自动识别、LC/ESR 与 Web 调试

## 唯一真源
- 本轮实现严格对照 `docs/TI 杯校内选拔题 2：简易元器件特性测试仪最终技术方案.md`。
- 不再把“开路 bring-up 固件”误当成完整作品；开路自检只是安全上电第一关。
- 当前暂不做实体按键控制；控制入口先用串口命令和 WiFi HTTP API。
- 显示优先级：先完成 Web 前后端显示，再补 OLED 本体显示。
- WiFi 凭据不能提交进 Git；固件支持 `src/wifi_secrets.h` 本地文件，仓库只提交 `src/wifi_secrets.example.h`。

## 当前目标
- 自动识别 R/C/L：MCU 本地状态机，依次做开路/直流分压、RC 曲线、LC 振荡判断。
- 电阻：GPIO14/1kΩ + GPIO27/10kΩ 分档测量。
- 大电容：GPIO16 放电 MOS + GPIO26/100kΩ RC 充电。
- 电感：GPIO18 吸合 Cref 继电器，GPIO32 读 LM393 方波，用 ESP32 PCNT 计频。
- 小电容：GPIO19 吸合 Lref 继电器，GPIO32 读 LM393 方波，用 ESP32 PCNT 计频。
- ESR 趋势：GPIO17 通过 220Ω 脉冲，ADC 抓初始跳变，输出 LOW/MID/HIGH 趋势。
- 最近 5 次记录：固件内存环形缓冲，Web/串口都可查看。
- Web 调试：ESP32 提供 HTTP JSON API；电脑端前端页面填写 ESP32 IP 后直接访问。
- WiFi 目标模式：优先让 ESP32 作为 STA 加入用户手机热点/同一子网，串口 `w` 打印 STA IP；AP 模式只作为没有本地凭据时的兜底。

## 实现清单
- [x] 正式原理图开路自检通过。
- [x] 旧单文件实验固件废弃，改成模块化结构。
- [x] 更新 `.gitignore`，保护本地 WiFi 凭据文件。
- [x] 增加统一测量结果模型和最近 5 次记录模块。
- [x] 增加继电器控制函数，支持 Cref/Lref 单独吸合；默认回到高阻安全态。
- [x] 增加 LC 测频模块：GPIO32 + ESP32 PCNT，输出频率、计数、状态。
- [x] 增加电感测量：Cref=100nF，公式 `L = 1 / ((2πf)^2 Cref)`。
- [x] 增加小电容测量：Lref=1mH，公式 `C = 1 / ((2πf)^2 Lref)`。
- [x] 增加 ESR 趋势模块：放电后短脉冲采样，输出 LOW/MID/HIGH/UNKNOWN。
- [x] 增加自动识别模块：直流探测 -> 电阻 -> RC 电容 -> LC 电感/小电容 -> 最终开路/未识别。
- [x] 增加 WiFi/Web API 模块：`/api/status`、`/api/measure/*`、`/api/records`。
- [x] 增加电脑端前端调试页：填写 ESP32 IP，触发测量并显示结果/记录。
- [x] 串口命令扩展：`x` 自动识别、`l` 电感、`k` 小电容、`e` ESR、`w` Web 状态。
- [x] 增加 `d` 全参考档 DUT 诊断命令，用于排查 10kΩ 接入后仍被 `x` 判 OPEN 的硬件/支路问题。
- [x] 增加 `t/y/z` 硬件诊断命令，用于排查继电器动作、GPIO32 方波输入和 RC 充电曲线。
- [x] 构建通过。
- [x] 上传到 COM8。
- [x] 串口回归测试：开路自检与开路自动识别通过。
- [ ] 串口回归测试：电阻、电容、LC 有/无信号、ESR 空载边界需要接入对应实物继续测。
- [ ] HTTP API 回归测试：创建本地 `src/wifi_secrets.h` 让 ESP32 加入手机热点/同一子网，串口 `w` 获取 STA IP 后由前端和脚本访问。

## 验收标准
- `pio run` 通过。
- `pio run -t upload --upload-port COM8` 通过。
- 当前 `TEST_X` 开路时，自动识别必须先尝试 RC/LC，再在都失败后返回 `OPEN`，不是只凭直流高电平提前返回。
- 接入电阻时，自动识别优先输出 `RESISTOR` 和阻值。
- 接入 10kΩ 到 `TEST_X-GND` 时，`x` 不能只凭 R1M 轻探测返回 OPEN；必须经过 R10K/R1K 强确认。
- 接入 1μF～100μF 电容时，自动识别输出 `CAPACITOR`、RC 容值和 ESR 趋势。
- 接入 100nF～110nF 电容时，RC 路径当前可输出约 `0.098uF～0.102uF`，自动识别可返回 `CAPACITOR`；LC 路径仍需硬件排查到 GPIO32 有方波后再作为小电容主路线。
- LC 支路没有稳定方波时，电感/小电容命令必须明确输出 `no_frequency`，不能伪造数值。
- 接入 100nF～110nF 小电容时，`x` 不能仅因直流开路而直接返回 OPEN；必须能看到 RC/LC 尝试日志。
- 后续接入电感或小电容并调好 LM393 后，LC 命令能输出频率和推算 L/C。
- 最近 5 次记录可通过串口和 Web API 查询。
- 前端页面能访问 ESP32 IP，触发自动识别并显示最近 5 条记录。

## 本轮实测结果
- 构建：`%USERPROFILE%\.platformio\penv\Scripts\pio.exe run` 通过。
- 上传：`%USERPROFILE%\.platformio\penv\Scripts\pio.exe run -t upload --upload-port COM8` 通过。
- 继电器安全修复前，开路自检曾全部掉到 `142mV`，判断为继电器控制脚持续输出导致实物模块误吸合或把 LC 支路带入 TEST_X。
- 修复后，继电器默认恢复高阻；`o` 开路自检结果为 `R1M≈2999mV`，`R100K/R10K/R1K≈3113mV`，全部 `open_or_above_range`。
- `x` 自动识别在 TEST_X 开路状态下返回 `OPEN | status=open_by_1m_probe`，符合当前实物状态。
- `w` 显示 Web 后端已启动为 AP 模式：`192.168.4.1`，SSID `ESP32-LCR-Tester`。
- 当前电脑没有连接 ESP32 AP，因此从 Windows 直接请求 `http://192.168.4.1/api/status` 超时；这属于网络连接条件未满足，不是固件构建失败。
- 新问题：10kΩ 接到 X 端后，`x` 输出 `R1M raw=3961 mv_cal=3044mV status=open_or_above_range` 并直接返回 OPEN；这和 10kΩ 到 GND 的理论分压不符，优先怀疑 1M 支路或 DUT-GND 回路没有真正接进 TEST_X。代码侧已计划避免 1M 轻探测直接给最终 OPEN。
- 最新复核：修复后 `x` 已继续检查 R10K/R1K，但两档仍为高电平；这把问题范围从“自动识别过早返回”收窄到“10kΩ DUT 没有和 TEST_X/ESP32 GND 形成真实分压回路”。下一步先用万用表通断档确认红夹/TEST_X 到 GPIO34 保护电阻节点、黑夹/GND 到 ESP32 GND、10kΩ 两端真实落点。
- 110nF 小电容新问题：直流探测像开路是正常现象，旧 `x` 流程提前返回 OPEN 属于自动识别算法问题；手动 `k` 已确认 LC 代码路径执行，但输出 `no_frequency`，说明还需要继续排 LC 硬件/继电器/LM393/GPIO32 方波链路。
- 10mH 电感和 110nF 电容均未得到 LC 频率，说明下一步重点不是公式，而是确认继电器是否吸合、标准 L/C 是否真正接入 TEST_X、LM393 是否起振/整形、GPIO32 是否收到方波。
- RC 计时修复：电容充电测量不能复用带 80ms 稳定等待的参考档启用函数；已新增无等待启用路径，让计时从 GPIO26 输出 HIGH 的瞬间开始。
- RC 修复后，100nF～110nF 实测 `z` 波形符合 10ms 左右时间常数，`c` 输出约 `0.102uF`；LC 支路仍是 `GPIO32` 无跳变，需要继续查继电器触点、振荡电路和 LM393 输出。

## 已知硬件注意事项
- GPIO18/GPIO19 控制的继电器模块触发极性可能是低电平触发，代码里必须集中配置，不能散落硬编码。
- 禁止同时吸合 Cref 和 Lref 两路继电器，避免 LC 标准件同时并入 TEST_X。
- ESR 只做趋势，不承诺精密 ESR 表读数。
- 小电容 100pF 级别很吃寄生电容；代码必须输出置信状态，不能假装高精度。
