# ESP32 简易元器件测试仪：串口读数说明

本项目的固件会把每一步测量都打印到串口。串口日志看起来比较长，是因为它同时输出了“调试过程”和“最终结论”两类信息。平时先看 `measurement | ...` 这一行；只有结果不对时，再回头看前面的 `resistor | ...`、`cap_status=...`、`lc_frequency | ...` 等调试行。

## 一、接线前提

- 被测元件统一接在 `TEST_X` 和 `GND` 之间。
- 红夹子接 `TEST_X`，黑夹子接 ESP32 的 `GND`。
- 如果读数永远像开路，优先检查鳄鱼夹、杜邦线、面包板电源负轨和 ESP32 `GND` 是否真正导通。
- 电解电容有正负极：负极必须接 `GND`。
- 测电容前尽量先让固件自动放电；如果怀疑电容残留电压，先断电后用电阻安全放电，不要直接短大电容。

## 二、常用串口命令

| 命令 | 用途 | 什么时候用 |
| --- | --- | --- |
| `h` | 打印帮助 | 忘记命令时用 |
| `x` | 自动识别 | 平时优先用，固件会尝试判断开路、电阻、电容、电感等 |
| `a` | 电阻自动量程 | 只想测电阻时用 |
| `1` | 强制 1k 参考档测电阻 | 测低阻，比如 100Ω～2kΩ |
| `0` | 强制 10k 参考档测电阻 | 测中等电阻，比如 2kΩ～10kΩ |
| `d` | 四档电阻诊断 | 已知接了电阻但结果不对时用 |
| `o` | 开路自检 | 什么都不接时检查各支路是否会误拉低 |
| `c` | 100kΩ RC 测大电容 | 主要用于 1uF～100uF 这类大电容 |
| `k` | LC 法测小电容 | 主要用于 100pF～100nF 这类小电容，需要 LC 振荡支路正常 |
| `l` | LC 法测电感 | 测电感，需要 Cref 继电器和 LM393 方波正常 |
| `e` | ESR 趋势 | 只输出 LOW/MID/HIGH 趋势，不是精密 ESR 表 |
| `t` | 继电器动作诊断 | 听继电器是否吸合，或用万用表量触点 |
| `y` | GPIO32 输入诊断 | 看 LM393 输出到 GPIO32 的方波有没有跳变 |
| `z` | RC 充电波形诊断 | 看 GPIO26 + 100kΩ 是否真的形成 RC 充电曲线 |
| `q` | 最近 5 次记录 | 查看最近几次最终测量结果 |
| `b` | OLED 状态/刷新 | 屏幕全黑或想手动刷新最近 5 次时用 |
| `w` | WiFi/Web 状态 | 查看 Web API 当前 IP |
| `s` | 安全空闲 | 关闭主动支路，回到安全态 |

## 三、Web 前端怎么用

当前固件已经提供 ESP32 HTTP 后端，电脑端前端放在 `web/` 目录。它的作用是把常用串口命令变成网页按钮，并显示当前结果和最近 5 次记录。

1. 确认本地存在 `src/wifi_secrets.h`。
   - 这个文件由 `src/wifi_secrets.example.h` 复制而来。
   - 它只放本机 WiFi/手机热点 SSID 和密码，已经被 `.gitignore` 忽略，不能提交。
2. 上传固件后看串口输出：

```text
web_status | mode=STA | ip=192.168.x.x
```

3. 在电脑上启动前端：

```powershell
cd web
npm run dev
```

4. 浏览器打开 `http://localhost:3000`，把串口里的 ESP32 IP 填进去。
5. 点击“自动识别”“电阻”“大电容 RC”“ESR 趋势”等按钮；每次测量后，右侧“最近 5 次记录”会自动刷新。

如果串口显示 `mode=AP`，说明 ESP32 没有连上手机热点，会退回自己的热点模式；这时可先用串口 `w` 看当前 IP，再检查 `src/wifi_secrets.h` 的 SSID/密码。

## 四、OLED 显示怎么排查

OLED 按最终方案走 I2C：

- `SDA` 接 ESP32 `GPIO21`
- `SCL` 接 ESP32 `GPIO22`
- `VCC` 按模块标注接 `3.3V` 或 `5V`
- `GND` 接 ESP32 `GND`

上电时串口会打印 OLED 状态：

```text
oled=ready | address=0x3C
```

如果屏幕全黑，先发串口命令 `b`。它会打印：

```text
oled_status | ready=true | address=0x3C
```

如果看到 `oled=not_found`，说明 ESP32 没在 `0x3C/0x3D` 扫描到屏幕，优先查 `SDA/SCL/VCC/GND`、OLED 地址和供电电压。

## 五、先看最终结论行

最终结论行长这样：

```text
measurement | type=RESISTOR | value=10420.791992ohm | status=ok | frequency=0.00Hz | esr=UNKNOWN | esr_pulse=0.00mV
```

字段含义：

| 字段 | 含义 | 怎么判断 |
| --- | --- | --- |
| `type` | 元件类型 | `RESISTOR` 电阻，`CAPACITOR` 电容，`INDUCTOR` 电感，`SMALL_CAPACITOR` 小电容，`OPEN` 开路，`SHORT` 近似短路，`UNKNOWN` 未识别 |
| `value` | 测量值 | 后面直接跟单位，比如 `ohm`、`uF`、`mH`、`nF` |
| `status` | 本次结果状态 | `ok` 表示可信；其他状态表示边界、失败或只做趋势 |
| `frequency` | LC 振荡频率 | 只对 `l`、`k` 或自动识别里的 LC 阶段有意义 |
| `esr` | ESR 趋势 | `LOW/MID/HIGH/UNKNOWN`，只表示趋势 |
| `esr_pulse` | ESR 脉冲相对放电后基线的跳变电压 | 只辅助观察，不要直接当 ESR 欧姆值 |

例子：

```text
measurement | type=RESISTOR | value=10420.791992ohm | status=ok
```

意思是：自动识别认为这是电阻，阻值约 `10420.8Ω`，也就是约 `10.42kΩ`。

```text
measurement | type=RESISTOR | value=226.765793ohm | status=ok
```

意思是：自动识别认为这是电阻，阻值约 `226.8Ω`，对应你接的 220Ω 电阻，误差在当前面包板和 ESP32 ADC 条件下是合理的。

```text
measurement | type=OPEN | value=0.000000 | status=open_after_dc_rc_lc_checks
```

意思是：直流探测像开路，RC 电容和 LC 振荡路径也没有识别到有效元件，固件最终判断当前是开路。

## 四、电阻调试行怎么看

电阻调试行长这样：

```text
resistor | range=R10K | Rref=10000ohm | raw=1964 | mv_cal=1684mV | mv_linear=1582.7mV | ratio=0.5103 | status=ok | Rx=10420.8ohm
```

字段含义：

| 字段 | 含义 | 怎么看 |
| --- | --- | --- |
| `range=R10K` | 当前启用的参考电阻档位 | 这是“已知参考电阻”，不是被测元件单位 |
| `Rref=10000ohm` | 参考电阻标称值 | 这里表示 GPIO27 通过 10kΩ 给 TEST_X 供电 |
| `raw` | ESP32 ADC 原始值 | 0～4095，只用于调试 |
| `mv_cal` | ESP32 校准后的毫伏值 | 当前主要用它计算阻值 |
| `mv_linear` | 按 raw 线性换算的毫伏值 | 只用于对比 ADC 是否明显异常 |
| `ratio` | `mv_cal / 3300mV` | 越接近 1 越像开路，越接近 0 越像低阻或短路 |
| `status` | 这一档的判断状态 | `ok` 才会给 `Rx` |
| `Rx` | 算出来的被测电阻 | 这才是你要看的被测电阻值 |

常见状态：

| `status` | 意思 | 下一步 |
| --- | --- | --- |
| `ok` | 当前档位能算出阻值 | 看 `Rx=...ohm` |
| `open_or_above_range` | 电压太高，像开路或阻值超量程 | 如果你明明接了电阻，查夹子/GND/面包板 |
| `low_voltage_short_or_under_range` | 电压太低，像短路、低阻，或这个档位不合适 | 对低阻用 `1` 或自动量程 |

重要说明：`R1M`、`R100K`、`R10K`、`R1K` 是参考档名字。比如 `range=R1M` 表示“用 1MΩ 参考电阻做轻探测”，不是说被测元件是 MΩ。

## 五、你这次日志怎么读

你贴的 10kΩ 电阻日志：

```text
resistor | range=R10K | Rref=10000ohm | raw=1964 | mv_cal=1684mV | ratio=0.5103 | status=ok | Rx=10420.8ohm
measurement | type=RESISTOR | value=10420.791992ohm | status=ok
```

读法：

- `range=R10K`：固件这次用了 10kΩ 参考档。
- `mv_cal=1684mV`：TEST_X 大约在半电源附近，符合 10kΩ 参考 + 10kΩ 被测的分压特征。
- `Rx=10420.8ohm`：被测电阻约 `10.42kΩ`。
- `measurement type=RESISTOR`：自动识别最终认为它是电阻。

你贴的 220Ω 电阻日志：

```text
measurement | type=RESISTOR | value=226.765793ohm | status=ok
```

读法：

- 被测电阻约 `226.8Ω`。
- 对 220Ω 标称电阻来说，这个结果符合当前阶段预期。
- 真实误差来自电阻本身公差、面包板接触、ESP32 ADC 误差和参考电阻标称误差。

你贴的开路日志：

```text
resistor | range=R1M | ... | status=open_or_above_range
open_probe_confirm | R1M looks open, checking R10K/R1K before RC/LC tests
resistor | range=R10K | ... | status=open_or_above_range
resistor | range=R1K | ... | status=open_or_above_range
cap_rc_start | connect capacitor between TEST_X and GND
lc_frequency | pulses=0 | frequency=0.00Hz | status=no_frequency
measurement | type=OPEN | status=open_after_dc_rc_lc_checks
```

读法：

- 1MΩ 轻探测先怀疑开路。
- 固件继续用 10kΩ 和 1kΩ 复核。
- 三档都像开路时，还不能马上下结论，因为小电容在直流下也像开路。
- 固件会继续尝试 RC 电容和 LC 振荡。
- 如果 RC/LC 都没有识别到有效元件，最终结论才是 `OPEN`。

## 六、电容输出怎么看

大电容 RC 命令 `c` 会输出类似：

```text
cap_rc_start | connect capacitor between TEST_X and GND
cap_charge | Rcharge=100000ohm | target_mv=2085.6 | start_mv=20
cap_status=ok | elapsed_ms=1000.00 | final_mv=2090 | C=10.000uF
measurement | type=CAPACITOR | value=10.000000uF | status=ok | esr=MID | esr_pulse=120.00mV
```

读法：

- `cap_rc_start`：开始电容测试。
- `start_mv`：放电后的起点电压，越接近 0 越好。
- `target_mv`：RC 法的目标电压，约等于 `0.632 * 3.3V`。
- `elapsed_ms`：从开始充电到到达目标电压的时间。
- `C=...uF`：按 `C = t / R` 算出的电容值。
- `measurement value=...uF`：最终电容值。

常见状态：

| 状态 | 意思 | 处理 |
| --- | --- | --- |
| `cap_status=ok` | 测到 RC 充电曲线 | 看 `C=...uF` |
| `discharge_failed` | 自动放电后电压仍太高 | 查 GPIO16 放电 MOS、电容极性、残余电压 |
| `timeout_or_no_capacitance` | 超时仍没到目标电压 | 可能电容太大、没接好、漏电大，或不是这个量程 |

注意：`c` 主要适合 `1uF～100uF` 这类大电容。当前实测 `100nF～110nF` 也能通过 RC 曲线测到约 `0.102uF`，但它已经接近 RC 法下限，更容易受导线寄生电容和程序采样延迟影响。`100pF～100nF` 最终仍应优先用 `k` 的 LC 小电容路线。`z` 命令可以用来观察 0ms～100ms 的实际充电曲线。

## 七、LC 和 ESR 输出怎么看

电感命令 `l` 或小电容命令 `k` 会先输出频率：

```text
lc_frequency | pulses=2000 | frequency=10000.00Hz | status=ok
measurement | type=INDUCTOR | value=2.533030mH | status=ok | frequency=10000.00Hz
```

读法：

- `pulses` 是 PCNT 在固定时间内数到的脉冲数。
- `frequency` 是换算出的 LC 振荡频率。
- `status=ok` 才会根据公式算 L 或 C。
- `status=no_frequency` 表示 GPIO32 没收到稳定方波，不能相信 L/C 数值。

ESR 命令 `e` 或电容自动测完后附带的 ESR 趋势：

```text
measurement | type=CAPACITOR | value=0.000000 | status=trend_only | esr=LOW | esr_pulse=50.00mV
```

读法：

- `esr=LOW/MID/HIGH` 是趋势，不是精密欧姆数。
- `esr_pulse` 是短脉冲峰值减去放电后基线的相对跳变电压，只用于调阈值和观察趋势。

## 八、最快排错表

| 现象 | 最可能原因 | 先做什么 |
| --- | --- | --- |
| 明明接了电阻，却一直 `OPEN` | 夹子、GND、面包板负轨或 TEST_X 节点断路 | 用万用表量 `TEST_X-GND` 是否等于被测阻值 |
| 低阻用 10k 档读数很怪 | 10k 档把 TEST_X 压到 ADC 低压区 | 用 `1` 或 `a` |
| 开路时读到低电压 | 某支路误接入、放电 MOS 未关、继电器误吸合 | 发 `s`，再发 `o` |
| 电容 `discharge_failed` | 电容没放干净、极性错、放电 MOS 没工作 | 先查 GPIO16 放电支路 |
| LC 一直 `no_frequency` | LM393 没有方波、继电器没吸合、LC 回路没振荡 | 先用示波器/逻辑分析仪看 GPIO32 |
| 100nF/110nF 被自动识别成 OPEN | 旧逻辑只做直流开路判断，或 LC 没有起振 | 新逻辑会继续尝试 RC/LC；若 `k` 仍是 `no_frequency`，先排 LC 硬件 |
| 电感和小电容都像电阻或开路 | LC/RC 支路没有被证明动作 | 依次发 `t`、`y`、`z`，先确认继电器、GPIO32 方波和 RC 曲线 |
| ESR 趋势不稳定 | ESP32 ADC 抓高速瞬态能力有限 | 只看趋势，后续用已知电容校准阈值 |

## 九、推荐读串口顺序

1. 先找最后一行 `measurement | ...`。
2. 看 `type`，确认识别成什么元件。
3. 看 `value` 后面的单位。
4. 看 `status` 是否为 `ok`。
5. 如果 `status` 不是 `ok`，再回头看前面的调试行。
6. 如果电阻读数异常，发 `d` 看四个参考档。
7. 如果电容读数异常，先确认电容范围：`1uF～100uF` 用 `c`，`100pF～100nF` 后续优先用 `k`。
