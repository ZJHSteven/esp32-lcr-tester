# 项目状态快照（保持短小：建议 <= 200~400 行）

## 当前结论（必须最新）
- 现状：正式原理图已接好面包板；10kΩ、220Ω 能被识别为电阻；100nF～110nF 电容经 RC 计时修复后，`c` 可测到约 `0.102uF`，`x` 可自动识别为 `CAPACITOR` 约 `0.098uF`；LC 线路仍无 GPIO32 方波。最新 `g/u` 实测说明 GPIO17 脉冲能把 TEST_X 打到高电平，LM393/GPIO32 能看到一次阈值翻转，但 Lref 吸合后 TEST_X 没有被 1mH 电感直流低阻钳到低电平，优先怀疑 Lref 继电器触点/电感/GND/节点接线并未真实接入。
- 已完成：GPIO34 ADC、电阻分压主干、GPIO16 放电 MOS 基础控制、GPIO17 ESR 脉冲安全态、GPIO18/19 继电器安全态、串口开路自检。
- 正在做：收敛 LC/Lref 支路无频率问题；RC 支路已经由 `z/c` 实测证明可工作；当前先确认 Lref/Cref 继电器触点和标准件是否真的接入 TEST_X，再判断敲钟法是否还能继续。
- 下一步：用万用表或新增诊断继续查 Lref：吸合时量 TEST_X 到 GND 是否约等于电感直流电阻、量继电器 COM-NO 是否闭合、量 Lref 另一端是否到 GND；同时给 Cref 支路补类似直流/RC 接入诊断。

## 关键决策与理由（防止“吃书”）
- 决策A：第一天只做电阻分压，不接 OLED、不做自动档位。（原因：先验证最核心的 ADC + 参考电阻测量链路。）
- 决策B：停止把 GPIO25 当 DAC 使用，回到 GPIO 输出 HIGH / INPUT 高阻态切换参考电阻支路。（原因：最终方案本来就是多参考电阻档位，且低阻端必须用 1kΩ 档。）
- 决策C：电阻分档边界暂定 2kΩ：100Ω～2kΩ 走 1kΩ 档，2kΩ～10kΩ 走 10kΩ 档。（原因：让 TEST_X 避开 ADC 低电压低置信区，同时保持中高阻测量稳定。）
- 决策D：现在正式接线已包含 GPIO16 放电 MOS，电容测试优先自动放电，再由 GPIO26 + 100kΩ 做 RC 充电。（原因：减少人工放电误差，也能顺便验证放电支路是否接对。）
- 决策E：旧 `src/main.cpp` 临时实验代码不继续维护，正式固件改为 `config`、`hardware_control`、`adc_reader`、`measure_resistor`、`measure_capacitor`、`serial_console` 分层。（原因：后续还要接 OLED、按键、记录、LC、ESR，单文件会很快不可维护。）
- 决策F：最终技术方案文档是唯一真源，代码必须覆盖自动识别、RC、LC、ESR、记录和显示；bring-up 阶段的 `a/c/o` 命令不能冒充完整作品。
- 决策G：WiFi 凭据不提交进仓库；固件使用本地忽略的 `src/wifi_secrets.h`，仓库只放示例文件。（原因：热点密码属于本地敏感信息。）
- 决策H：当前先做串口 + Web 控制，不做实体按键；显示先做 Web 前端，再做 OLED。（原因：Web 更适合脚本化测试和快速调硬件。）
- 决策I：`x` 自动识别里的 1MΩ 只能作为开路轻探测，不能单独返回 OPEN；必须再用 10kΩ/1kΩ 参考档确认。（原因：10kΩ 接入时 R1M 仍读到 3044mV，说明可能存在 1M 支路或 DUT-GND 回路接线异常，软件不能过早结束。）
- 决策J：WiFi 正式调试目标是 STA 模式加入手机热点/同一子网；AP 模式只保留为没有本地凭据时的兜底。（原因：用户希望电脑和 ESP32 同在手机热点下，通过 ESP32 的局域网 IP 访问 Web API。）
- 决策K：自动识别不能在 R1M/R10K/R1K 都像开路时立刻返回 OPEN；必须继续尝试 RC 电容和 LC 振荡。（原因：小电容在直流下天然像开路，110nF 实测暴露了旧状态机的误判。）
- 决策L：当前 LC 原理图不能当作完整振荡器继续调参。（原因：EasyEDA 当前页显示 Lref/Cref 只是通过继电器并到 TEST_X-GND，LM393 只比较 TEST_X 与 1.65V 参考并输出到 GPIO32，没有把输出反馈到 LC 回路，也没有独立激励源；因此 `l/k` 的 `no_frequency` 与电路拓扑一致。）
- 决策M：新增 `g` 敲钟法实验模块，但暂不接入正式自动识别。（原因：100nF 电容已能用 RC 法粗测；敲钟法可能复用 ESR 脉冲和 Lref 验证 LC 衰减振铃是否可捕捉，适合作为独立实验，不应影响当前稳定的 RC 路径。）
- 决策N：敲钟法暂不能直接判死刑，先把 Lref 接入链路作为硬件故障排查。（原因：`pulse_only` 已证明 GPIO17 可以给 DUT 充电且 LM393/GPIO32 能单次翻转；但 `u` 显示 Lref ON 时 100k/1k 上拉仍是 3113mV，不符合 1mH 到 GND 的直流低阻特征。）

## 最新实测记录
- 串口设备：`COM8`，识别为 CH340 USB-SERIAL。
- 上传结果：成功；芯片为 ESP32-D0WD-V3 revision v3.1；上传日志显示 `VRef calibration in efuse`。
- 10kΩ 参考 + 10kΩ 待测：`Vx` 约 1047~1050mV，`Vx/Vopen` 约 0.5057~0.5071，估算 `Rx` 约 10.23kΩ~10.29kΩ。
- 串口命令验证：`h` 正常打印帮助；`o` 在待测电阻未拔掉时会拒绝错误开路校准；`i` 能恢复理论开路电压；未知命令会提示。
- 低阻端补充记录：10kΩ 参考档测 220Ω 时 raw 接近 0，说明该点已经掉到 ADC 低压低置信区；应改用 1kΩ 参考档。
- GPIO 多档实测：当前 220Ω 待测电阻接 1kΩ 参考档时，串口稳定输出 `mv_cal≈617~618mV`，估算 `Rx≈230.0~230.4Ω`，误差约 +4.5%，明显优于 10kΩ 参考档；`p` 暂停自动测量、`r` 恢复自动测量均已验证。
- 模块化固件命令：`h` 帮助；`o` 开路自检；`1` 只测 1k 档；`0` 只测 10k 档；`a` 单次自动分档；`m` 开启周期自动测量；`p` 暂停并安全空闲；`c` 自动放电后 100kΩ RC 测电容；`s` 立即安全空闲。
- 正式接线开路自检：`R1M raw=3972 mv_cal=3051mV`，`R100K/R10K/R1K raw=4095 mv_cal=3113mV`，四档状态均为 `open_or_above_range`；说明当前 `TEST_X` 开路没有被异常拉低。
- 方案缺口核对：自动识别状态机、LC 计频、电感、小电容、ESR 趋势、最近 5 次记录、Web 显示、OLED 显示仍需补齐。
- 已补齐固件骨架：自动识别、LC PCNT 计频、电感/小电容公式、ESR 趋势、最近 5 次记录、ESP32 HTTP API、电脑端 Web 前端。
- 当前验证：`pio run` 通过，上传 COM8 通过；TEST_X 开路时 `o` 四档高电平，`x` 自动识别为 `OPEN`。
- 重要修复：继电器默认不能持续输出空闲电平；实测会把 TEST_X 拉到约 142mV，已恢复为默认高阻，只在 LC 命令期间主动吸合。
- 当前新异常：10kΩ 接到 X 端后，`x` 打印 `R1M raw=3961 mv_cal=3044mV status=open_or_above_range` 并返回 `OPEN | open_by_1m_probe`；理论上 1M 参考 + 10kΩ 到 GND 应接近 33mV，所以优先排查 GPIO25/1M 支路是否接到 TEST_X、10kΩ 是否真接 `TEST_X-GND`、GND 是否共地。
- 本轮软件修复：`x` 不再只凭 1MΩ 轻探测直接返回 OPEN；会继续用 R10K/R1K 强确认。新增串口 `d` 命令，可在已知 DUT 接入时打印 R1M/R100K/R10K/R1K 四档诊断。
- 本轮验证状态：`pio run` 已通过；上传 COM8 当前失败，PlatformIO/esptool 报 `Could not open COM8`，随后 pyserial 打开 COM8 报 `PermissionError(13, 拒绝访问)`，判断端口被其他程序占用或串口监视器未关闭，需释放串口后再上传并实测 `d`/`x`。
- 用户手动上传后实测：10kΩ 仍接在 X 端时，`x` 已执行 R1M -> R10K -> R1K 复核，但 R10K/R1K 都读到 `raw=4095 mv_cal=3113mV open_or_above_range`。理论上 10kΩ DUT 接在 `TEST_X-GND` 时，R10K 档应接近半电源电压，R1M 档应接近低电压；因此当前优先判断为硬件连接问题：DUT 没有真正接到 ADC 所在的 TEST_X 节点、另一端没有接到 ESP32 GND、面包板电源负轨断开，或夹子/导线/端子接触不通。
- 根因确认：上一条 10kΩ 一直 OPEN 的直接原因是鳄鱼夹断路；更换夹子后，10kΩ 电阻 `R10K` 档读到 `mv_cal=1684mV`、`Rx=10420.8Ω`，自动识别输出 `RESISTOR 10420.8ohm`；220Ω 电阻自动识别输出 `RESISTOR 226.8ohm`；开路输出 `OPEN open_confirmed_by_R1M_R10K_R1K`。
- 已新增 `README.md`，用初学者视角解释串口日志字段、单位、状态、命令和常见排错表。
- 110nF 电容实测：旧 `x` 流程在 R1M/R10K/R1K 都高电平后返回 `OPEN`；手动发送 `k` 后输出 `lc_frequency | pulses=0 | frequency=0.00Hz | status=no_frequency`，说明 LC 小电容代码路径已执行，但 GPIO32 没收到振荡方波。
- 本轮软件修复：`x` 的直流开路确认只作为“直流像开路”，后续会继续尝试 RC/LC；只有 RC/LC 都失败后才返回 `OPEN | status=open_after_dc_rc_lc_checks`。
- 新增硬件诊断命令：`t` 依次吸合 Cref/Lref 继电器；`y` 统计 GPIO32 高低电平和跳变；`z` 打印 GPIO26 + 100kΩ 的 RC 充电波形采样点。
- 硬件诊断实测：`t` 显示 GPIO18/GPIO19 可被拉到 active low，但这只能证明 ESP32 控制脚动作，仍需听继电器或量触点确认吸合；`y` 输出 `high_samples=0 low_samples=1000 transitions=0`，说明 GPIO32 当前没有收到 LC/LM393 方波；`l/k` 仍为 `no_frequency`。
- 发现并修复 RC 计时 bug：原 `enableReferenceRange()` 会等待 80ms 再返回，导致 `c/z` 在开始计时前已把 100nF～1uF 电容充了一大截；已新增 `enableReferenceRangeNoSettle()`，RC 测量从 GPIO26 输出 HIGH 的瞬间开始计时。
- RC 修复后实测 100nF～110nF：`z` 输出 `t_ms=0 mv=142`、`1ms=408`、`2ms=703`、`5ms=1401`、`10ms=2117`、`20ms=2713`，曲线符合约 10ms 时间常数；`c` 输出 `elapsed_ms=10.17`、`C=0.102uF`，说明 GPIO26 + 100kΩ RC 充电链路已正常。
- LC 复测：`y` 仍为 `high_samples=0 low_samples=1000 transitions=0`，`l/k` 均为 `no_frequency`；当前 LC 问题不是公式，而是 GPIO32 没收到 LM393 方波。
- EasyEDA 复核：当前工程 `esp32-lcr-tester`、页面 `P1_System_Draft` 的 LC 部分为 `TEST_X -> 继电器 -> Cref/Lref -> GND`，LM393 输出只到 GPIO32。用户已确认继电器到 X、LM393 到 X 等静态通断基本正常；因此当前最可能根因不是“哪根线断”，而是原理图没有起振/补能闭环。
- 自动识别更新：RC 自动识别接受阈值下调到 `CAP_RC_AUTO_MIN_VALID_UF=0.05uF`，让实测可用的 100nF～110nF 电容能通过 RC 路径被识别。
- 自动识别回归：接着当前 100nF～110nF 电容运行 `x`，输出 `cap_status=ok | elapsed_ms=9.81 | C=0.098uF`，最终 `measurement | type=CAPACITOR | value=0.098060uF`，说明电容不再被误判为 OPEN/RESISTOR。
- 100uF 电容新暴露问题：`x` 在电阻阶段返回 `OPEN open_or_above_range` 后提前结束，未继续走 RC；已修复为电阻阶段 OPEN 时继续尝试 RC/LC，只有都失败后才最终 OPEN。
- ESR 趋势修复：原实现把放电后基线 `142mV` 当成脉冲峰值，容易把底噪误计入 ESR；已改为 `peakMv - startMv` 的相对跳变。
- 100uF 电容手动 `c` 实测：`elapsed_ms=11224.39`、`C=112.244uF`、ESR 趋势 `MID`。该误差约 +12%，对普通 100uF 电解电容可能仍在元件容差内；后续需要用万用表/LCR 表量实际电容和 100kΩ 参考电阻，才能区分元件容差与系统误差。
- 当前上传状态：本轮修复已 `pio run` 通过；上传 COM8 被占用/枚举问题挡住，需关闭串口监视器后再上传验证 `x/e`。
- 自动识别 RC 探测修复：`Rcharge=100000ohm` 表示 GPIO26 通过 100kΩ 参考电阻给 DUT 充电，不是 100nF。`x` 之前只给 RC 探测 3 秒，100uF + 100kΩ 正常需要约 10 秒才能到 63.2% 目标电压，因此会在 `last_mv≈783mV` 时超时并误转 LC；现已增加 `slow_charge_detected`，短探测看到电压明显上升时会继续完整 35 秒 RC 测量。
- 100uF 精度复核：用户用手持 LCR 表测得该电解电容为 `102.4uF`，而固件按 `3300mV * 63.2% = 2085.6mV` 阈值测得 `113.347uF`，误差约 +10.7%。根因是当前 ESP32 ADC 校准高端开路读数约 `3113mV`，不是 3300mV；已改为 `start_mv + (open_mv - start_mv) * 63.2%`，并新增串口 `v` 命令在 TEST_X 空接时校准 RC 高端电压。
- 敲钟法实验实测 1：`g` 的 connected 模式多档脉冲结果全部 `start_level=1 end_level=1 edges=0`，说明 LM393 输出一直为高电平，没有被当前脉冲/振铃拉过阈值。已追加 `charge_then_relay` 模式：先用 GPIO17 给 DUT 电容充电，再吸合 Lref 捕捉继电器接入瞬间的振铃，并输出 `mv=before/charged/after` 辅助判断脉冲是否真的给 TEST_X 注入了能量。
- 新增 LM393 独立诊断：`j` 命令不走 LC/敲钟，而是用 GPIO26 + 100kΩ 让 TEST_X 从低电压慢慢上升，同时打印 GPIO32 电平。它用于确认 LM393 是否能在 TEST_X 跨过 VREF 时翻转；如果不翻转，后续应优先排 LM393 硬件链路。
- 敲钟法实验实测 2：新版 `g` 增加 `pulse_only/connected/charge_then_relay`、GPIO32 高低样本、边沿时间、中断捕捉和 Lref 接入后毫秒级电压曲线。`pulse_only` 显示 TEST_X 可由 `142mV` 被 GPIO17+220Ω 打到 `3113mV`，GPIO32 出现 1 次阈值翻转；`connected` 仍 `edges=0`；`charge_then_relay` 只有 1 次边沿；中断捕捉 `edges=0`；Lref 接入后电压从 `3113mV` 缓慢降到约 `2339mV/200ms`，没有出现可计频高速振铃。
- Lref 直流夹位实测：新增 `u` 命令后，结果为 `off_100k_mv=3113 | on_100k_mv=3113 | on_1k_mv=3113 | off_1k_mv=3113`，状态 `not_clamping_check_relay_contact_lref_inductor_gnd_or_wrong_node`。如果 Lref 真的接成 `TEST_X -> 1mH -> GND`，吸合后用 1k 上拉也不应到 3.1V，因此下一步优先查 Lref 继电器触点、电感本体、GND 端和是否接错 NO/NC/COM。
- 用户蜂鸣档复核：电感两端导通，电感到 GND 导通，电感到 NO2 导通，继电器吸合时 NO2 到 COM 导通，COM 到 TEST_X 导通。该证据说明静态通断链路看起来是通的，因此问题转向“固件吸合的是不是同一继电器通道、NO2 对应 IN 几、以及蜂鸣档 TEST_X 是否等于 ADC 所在 TEST_X”。
- Lref 长窗口诊断：新版 `u` 打印继电器控制脚和强制放电对照。实测 `lref_gpio19=0 active_level=0`，说明代码确实在拉低 GPIO19；`cref_gpio18=1` 表示 Cref 路释放；`forced_discharge_1k_mv=142` 说明 ADC/TEST_X/GND 参考本身能被 GPIO16 拉低；但 `on_1k_mv=3113` 仍显示 Lref ON 时没有把 ADC 所见 TEST_X 钳到低电平。下一步最优先核对继电器模块通道映射：NO2/COM2 是否真的由 IN2/GPIO19 控制，以及蜂鸣档所量的 TEST_X 是否和 GPIO34 ADC 保护电阻后的 TEST_X 是同一点。
- 根因修复：用户观察串口 `t` 时物理 CH2 先闭合、CH1 后闭合，而代码原本认为 `t` 先触发 Cref(GPIO18)、再触发 Lref(GPIO19)。结合 Lref 实物接在 NO2/CH2，确认逻辑映射反了。已改为 `PIN_RELAY_LREF=18`、`PIN_RELAY_CREF=19`，并更新串口引脚打印。
- 映射修复后验证：新版 `u` 输出 `on_no_pull_mv=142 | on_100k_mv=142 | on_1k_mv=142 | off_1k_mv=3113 | forced_discharge_1k_mv=142`，状态 `ok_low_impedance_path_present`，说明 Lref 现在确实能把 TEST_X 低阻钳到 GND。
- 映射修复后敲钟复测：新版 `g` 中 `connected` 模式已变为 `mv=142/144/142`，说明 Lref 直流低阻真实接入；`charge_then_relay` 中断捕捉到 `edges=23`，但边沿集中在约 `6766~6778us`，估算 `297kHz`，更像继电器触点弹跳或比较器毛刺，不像 1mH+100nF 理论约 15.9kHz 的 LC 振铃。当前结论：通道映射问题已修复，敲钟法还没得到可用振铃。
- 本轮 100nF 实物复测：上传当前固件后发送 `g`，`pulse_only` 能把 TEST_X 从 `142mV` 打到 `3113mV`，说明 GPIO17 注入和 LM393 单次阈值翻转链路可用；`connected` 只有约 1 个边沿，说明 Lref 已接入时没有稳定自由振铃；`charge_then_relay` 有 `7~11` 个边沿，但估算为 `75kHz~111kHz`、反推 `4.503nF~2.052nF`，明显不是当前 100nF DUT 的 LC 周期。已把 `g` 的判定收紧：未验证边沿只显示 `C_untrusted`，不再作为有效 `measurement.value`。
- 最新再次复测：`charge_then_relay` 最终打印为 `edges=13 | frequency=133333.33Hz | C_untrusted=1.425nF | verdict=unvalidated_edges_not_lc_value`，`measurement | type=SMALL_CAPACITOR | value=0.000000 | status=ringdown_edges_unvalidated`。这确认当前敲钟法只抓到了继电器接入瞬间的毛刺/弹跳，没有拿到可用于 100nF 反推的自由振铃。
- Web 前端推进：已从 Windows 当前 WLAN 读取到手机热点 SSID，并生成本机忽略的 `src/wifi_secrets.h` 用于 STA 联网烧录测试；该文件不提交。新增 `web/server.mjs` 与 `web/package.json`，可在电脑上 `cd web && npm run dev` 启动本地前端；`web/app.js` 已改为保存 ESP32 IP，并在每次测量按钮完成后自动刷新最近 5 次记录。验证：`node --check web/app.js`、`node --check web/server.mjs`、`pio run` 均通过，`http://127.0.0.1:3000/` 已能返回前端页面。
- WiFi STA 实测闭环：电脑当前连接 `张家赫的iPhone` 2.4GHz WPA2 热点后，ESP32 成功以 STA 模式加入同一网络，串口 `w` 输出 `web_status | mode=STA | ip=172.20.10.11`。电脑端 HTTP 实测 `/api/status` 返回 `stationConnected=true`，`/api/measure/identify` 返回 `CAPACITOR 0.09029uF status=ok`，随后 `/api/records` 能读回该记录，说明“网页按钮等价串口命令 + 最近 5 次记录”后端闭环已通。
- OLED 显示骨架：新增 `display_ui.h/.cpp`，按最终方案使用 GPIO21/GPIO22 I2C，自动探测 SSD1306 常见地址 `0x3C/0x3D`；启动后显示 WiFi/IP，每次 `recordsAdd()` 后刷新最近 5 次记录，串口 `b` 可打印 OLED 状态并手动刷新。`platformio.ini` 已加入 Adafruit SSD1306/GFX 依赖，`pio run` 通过，当前依赖解析为 `Adafruit SSD1306 2.5.16`、`Adafruit GFX Library 1.12.6`。
- OLED 实物验证：上传 OLED 版固件后，串口 `b` 返回 `oled_status | ready=true | address=0x3C`，说明 ESP32 已经在 GPIO21/GPIO22 I2C 总线上找到 SSD1306。随后 HTTP `/api/measure/identify` 返回 `CAPACITOR 0.09021uF status=ok`，`/api/records` 能读回记录；固件路径上 `recordsAdd()` 已触发 OLED 最近记录刷新。

## 常见坑 / 复现方法
- 坑1：GPIO34 只能输入，不能输出；只能接 TEST_X 做 ADC 采样。
- 坑2：待测电阻必须从 TEST_X 接到 GND，不能接到 3.3V。
- 坑3：任意 GPIO 参考支路到 TEST_X 之间必须串联对应参考电阻，不能让 GPIO 直接短到 GND。
- 坑4：多个参考支路不能同时输出 HIGH，否则参考电阻会并联，公式会失效。
- 坑5：大电容 RC 测试前必须先手动放电到接近 0V，否则程序会拒绝开始计时。
- 坑6：继电器模块触发极性未单独确认前，GPIO18/19 默认保持高阻，不主动吸合，避免 Cref/Lref 误并到 TEST_X。
- 坑7：当前 `TEST_X` 开路 bring-up 不要默认开启周期测量；先用 `o` 逐档看开路读数，确认没有短路/误接入后再接 DUT。
- 坑8：自动识别的 1MΩ 轻探测不能当最终开路结论；已知电阻接入后若仍判 OPEN，先发 `d` 看四个参考档是否都能影响 TEST_X。
- 坑9：`R1M/R10K/R1K` 是参考电阻档位名，不是被测元件单位；真正被测值看 `Rx=...ohm` 或最终 `measurement | value=...`。
- 坑10：小电容直流测量会像开路；如果 `k` 输出 `no_frequency`，不是代码没调用 LC，而是 LC 振荡链路当前没有给 GPIO32 方波。
- 坑11：`l/k` 返回 `no_frequency` 时不要继续调公式，先确认继电器触点真的接入标准件、LM393 输出有 3.3V 上拉、GPIO32 能看到跳变。
- 坑12：`t` 只能证明 ESP32 控制脚拉低，不能证明继电器触点闭合；必须用耳朵听或万用表量 COM-NO。
- 坑13：`g` 看到 GPIO17 能把 TEST_X 拉到 3113mV 时，如果 Lref 理论上已经接到 GND，这反而说明 Lref 直流接入不成立；先跑 `u` 或用万用表量 TEST_X-GND 电阻，不要继续只调振铃参数。
- 坑14：`charge_then_relay` 的密集边沿很可能来自继电器触点弹跳或 LM393 毛刺；除非 `connected` 模式能稳定出现接近 1mH+100nF 理论约 15.9kHz 的多边沿，否则不能把这些边沿换算成电容值。
