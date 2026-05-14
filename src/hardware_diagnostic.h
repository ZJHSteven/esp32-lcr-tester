#pragma once

/*
  文件作用：
  - 本文件声明“硬件动作诊断”命令。
  - 这些命令不是最终作品的测量算法，而是 bring-up 阶段用来确认：
    1) 继电器控制脚有没有真的动作；
    2) LM393 到 GPIO32 的频率输入有没有跳变；
    3) GPIO26 + 100kΩ 的 RC 充电曲线是否真的存在。
  - 把诊断命令单独放在这里，避免把排线/查硬件的临时代码混进正式测量算法。
*/

void runRelayActuationDiagnostic();
void runLcInputLevelDiagnostic();
void runRcChargeWaveformDiagnostic();
void runLm393ThresholdDiagnostic();
void runLrefDcClampDiagnostic();
