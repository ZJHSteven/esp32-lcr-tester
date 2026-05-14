/*
 * 74x31 洞洞板施工图生成器。
 *
 * 这个脚本不尝试替代专业 PCB 自动布线器。它的目标更具体：
 * 1. 固定 74 列 x 31 行洞洞板坐标系，避免口头描述焊接位置时产生歧义。
 * 2. 把当前 EasyEDA 原理图的关键网络导出成 JSON，方便后续复核“洞洞板图是否漏网”。
 * 3. 生成顶面元件布局图、底面焊接/飞线参考图、CSV 接线清单和 Markdown 施工说明。
 *
 * 注意：洞洞板是人工施工件，第一版布局必须留出飞线和模块尺寸修正余量。
 * 如果实物 ESP32 开发板、OLED、ADS1115 或继电器模块的排针尺寸不同，
 * 应先改本文件里的 placements，再重新运行脚本。
 */

import { mkdir, writeFile } from "node:fs/promises";
import path from "node:path";

const BOARD_COLS = 74;
const BOARD_ROWS = 31;
const HOLE_PITCH = 14;
const MARGIN = 34;
const OUT_DIR = path.resolve("docs/perfboard");
const BRIDGE_URL = "http://127.0.0.1:49620/execute";

const netColors = {
  GND: "#111827",
  "3V3": "#dc2626",
  "5V_RELAY_MODULE": "#f97316",
  TEST_X: "#2563eb",
  GPIO34_ADC_IN: "#7c3aed",
  GPIO14_R1K: "#059669",
  GPIO27_R10K: "#0d9488",
  GPIO26_R100K: "#16a34a",
  GPIO25_R1M: "#65a30d",
  GPIO17_ESR_PULSE: "#b45309",
  GPIO16_DISCHARGE: "#9333ea",
  GPIO32_LC_FREQ: "#db2777",
  LM393_VREF: "#64748b",
  GPIO18_RELAY_CREF_IN1: "#0891b2",
  GPIO19_RELAY_LREF_IN2: "#0284c7",
  CREF_RELAYED: "#1d4ed8",
  LREF_RELAYED: "#4338ca",
  I2C_SCL: "#be123c",
  I2C_SDA: "#e11d48",
  ESP32_EN: "#475569",
};

const placements = [
  {
    ref: "U2",
    label: "ESP32 DevKit / 核心板排针接口",
    kind: "module",
    x1: 3,
    y1: 6,
    x2: 18,
    y2: 22,
    pins: [
      ["1", "EN", 4, 21, "ESP32_EN"],
      ["4", "D34", 4, 18, "GPIO34_ADC_IN"],
      ["6", "D32", 4, 16, "GPIO32_LC_FREQ"],
      ["8", "D25", 4, 14, "GPIO25_R1M"],
      ["9", "D26", 4, 13, "GPIO26_R100K"],
      ["10", "D27", 4, 12, "GPIO27_R10K"],
      ["11", "D14", 4, 11, "GPIO14_R1K"],
      ["14", "GND", 4, 8, "GND"],
      ["15", "VIN", 4, 7, "5V_RELAY_MODULE"],
      ["19", "GND", 17, 7, "GND"],
      ["23", "3V3", 17, 8, "3V3"],
      ["24", "GND", 17, 9, "GND"],
      ["28", "RX2/D16", 17, 13, "GPIO16_DISCHARGE"],
      ["29", "TX2/D17", 17, 14, "GPIO17_ESR_PULSE"],
      ["31", "D18", 17, 16, "GPIO18_RELAY_CREF_IN1"],
      ["32", "D19", 17, 17, "GPIO19_RELAY_LREF_IN2"],
      ["33", "D21", 17, 18, "I2C_SDA"],
      ["36", "D22", 17, 21, "I2C_SCL"],
    ],
  },
  {
    ref: "J2",
    label: "OLED I2C 1x4",
    kind: "header",
    pins: [
      ["1", "GND", 24, 4, "GND"],
      ["2", "3V3", 25, 4, "3V3"],
      ["3", "SCL", 26, 4, "I2C_SCL"],
      ["4", "SDA", 27, 4, "I2C_SDA"],
    ],
  },
  {
    ref: "U3",
    label: "ADS1115 可选模块/转接板",
    kind: "module",
    x1: 22,
    y1: 8,
    x2: 32,
    y2: 14,
    pins: [
      ["VDD", "3V3", 22, 9, "3V3"],
      ["GND", "GND", 22, 10, "GND"],
      ["SCL", "SCL", 22, 11, "I2C_SCL"],
      ["SDA", "SDA", 22, 12, "I2C_SDA"],
      ["A0", "TEST_X", 32, 10, "TEST_X"],
      ["A1", "GND", 32, 11, "GND"],
      ["ADDR", "GND", 32, 12, "GND"],
    ],
  },
  {
    ref: "R9",
    label: "1k ADC保护",
    kind: "resistor",
    pins: [
      ["1", "GPIO34", 23, 18, "GPIO34_ADC_IN"],
      ["2", "TEST_X", 33, 18, "TEST_X"],
    ],
  },
  {
    ref: "R1",
    label: "1k 档位",
    kind: "resistor",
    pins: [
      ["1", "GPIO14", 23, 11, "GPIO14_R1K"],
      ["2", "TEST_X", 36, 11, "TEST_X"],
    ],
  },
  {
    ref: "R2",
    label: "10k 档位",
    kind: "resistor",
    pins: [
      ["1", "GPIO27", 23, 12, "GPIO27_R10K"],
      ["2", "TEST_X", 36, 12, "TEST_X"],
    ],
  },
  {
    ref: "R3",
    label: "100k 充电/档位",
    kind: "resistor",
    pins: [
      ["1", "GPIO26", 23, 13, "GPIO26_R100K"],
      ["2", "TEST_X", 36, 13, "TEST_X"],
    ],
  },
  {
    ref: "R4",
    label: "1M 轻探测",
    kind: "resistor",
    pins: [
      ["1", "GPIO25", 23, 14, "GPIO25_R1M"],
      ["2", "TEST_X", 36, 14, "TEST_X"],
    ],
  },
  {
    ref: "R5",
    label: "220R ESR脉冲",
    kind: "resistor",
    pins: [
      ["1", "GPIO17", 23, 16, "GPIO17_ESR_PULSE"],
      ["2", "TEST_X", 36, 16, "TEST_X"],
    ],
  },
  {
    ref: "Q1",
    label: "AO3400A 放电MOS转接",
    kind: "module",
    x1: 41,
    y1: 18,
    x2: 45,
    y2: 22,
    pins: [
      ["G", "GATE", 41, 19, "GPIO16_DISCHARGE"],
      ["S", "GND", 43, 21, "GND"],
      ["D", "TEST_X", 45, 19, "TEST_X"],
    ],
  },
  {
    ref: "R10",
    label: "100k 栅极下拉",
    kind: "resistor",
    pins: [
      ["1", "GATE", 41, 23, "GPIO16_DISCHARGE"],
      ["2", "GND", 41, 28, "GND"],
    ],
  },
  {
    ref: "R11",
    label: "10k EN上拉",
    kind: "resistor",
    pins: [
      ["1", "3V3", 20, 3, "3V3"],
      ["2", "EN", 20, 21, "ESP32_EN"],
    ],
  },
  {
    ref: "J1",
    label: "DUT夹子端子",
    kind: "terminal",
    pins: [
      ["1", "TEST_X", 48, 5, "TEST_X"],
      ["2", "GND", 50, 5, "GND"],
    ],
  },
  {
    ref: "U4",
    label: "LM393 DIP8/SOP8转接",
    kind: "ic",
    x1: 48,
    y1: 10,
    x2: 53,
    y2: 15,
    pins: [
      ["1", "OUT", 48, 11, "GPIO32_LC_FREQ"],
      ["2", "VREF", 48, 12, "LM393_VREF"],
      ["3", "TEST_X", 48, 13, "TEST_X"],
      ["4", "GND", 48, 14, "GND"],
      ["8", "3V3", 53, 11, "3V3"],
      ["7", "NC", 53, 12, ""],
      ["6", "GND", 53, 13, "GND"],
      ["5", "GND", 53, 14, "GND"],
    ],
  },
  {
    ref: "R6",
    label: "100k Vref上臂",
    kind: "resistor",
    pins: [
      ["1", "3V3", 56, 11, "3V3"],
      ["2", "VREF", 56, 13, "LM393_VREF"],
    ],
  },
  {
    ref: "R7",
    label: "100k Vref下臂",
    kind: "resistor",
    pins: [
      ["1", "VREF", 58, 13, "LM393_VREF"],
      ["2", "GND", 58, 28, "GND"],
    ],
  },
  {
    ref: "R8",
    label: "10k LM393输出上拉",
    kind: "resistor",
    pins: [
      ["1", "3V3", 55, 9, "3V3"],
      ["2", "OUT/GPIO32", 50, 9, "GPIO32_LC_FREQ"],
    ],
  },
  {
    ref: "J3",
    label: "4路继电器逻辑端",
    kind: "header",
    pins: [
      ["1", "IN4备用", 69, 5, ""],
      ["2", "IN3备用", 69, 6, ""],
      ["3", "IN2/GPIO19", 69, 7, "GPIO19_RELAY_LREF_IN2"],
      ["4", "IN1/GPIO18", 69, 8, "GPIO18_RELAY_CREF_IN1"],
      ["5", "DC-/GND", 69, 9, "GND"],
      ["6", "DC+/VIN", 69, 10, "5V_RELAY_MODULE"],
    ],
  },
  {
    ref: "J4",
    label: "继电器CH1触点",
    kind: "terminal",
    pins: [
      ["1", "NC1空", 68, 15, ""],
      ["2", "COM1/TEST_X", 68, 17, "TEST_X"],
      ["3", "NO1/Cref", 68, 19, "CREF_RELAYED"],
    ],
  },
  {
    ref: "J5",
    label: "继电器CH2触点",
    kind: "terminal",
    pins: [
      ["1", "NC2空", 68, 22, ""],
      ["2", "COM2/TEST_X", 68, 24, "TEST_X"],
      ["3", "NO2/Lref", 68, 26, "LREF_RELAYED"],
    ],
  },
  {
    ref: "C1",
    label: "Cref 100nF",
    kind: "capacitor",
    pins: [
      ["1", "CREF_RELAYED", 62, 19, "CREF_RELAYED"],
      ["2", "GND", 61, 28, "GND"],
    ],
  },
  {
    ref: "L1",
    label: "Lref 1mH",
    kind: "inductor",
    pins: [
      ["1", "LREF_RELAYED", 62, 26, "LREF_RELAYED"],
      ["2", "GND", 63, 28, "GND"],
    ],
  },
];

const routes = [
  ["GND", "bus", [[2, 28], [72, 28]], "底面裸铜线/焊锡桥：全板主地线"],
  ["3V3", "bus", [[19, 3], [60, 3]], "底面 3.3V 母线，远离 TEST_X"],
  ["5V_RELAY_MODULE", "wire", [[4, 7], [65, 10], [69, 10]], "绝缘飞线：只给继电器模块 DC+，不要接入 TEST_X"],
  ["3V3", "wire", [[17, 8], [17, 3]], "ESP32 3V3 到 3.3V 母线"],
  ["GND", "wire", [[4, 8], [4, 28]], "ESP32 左侧 GND 到主地线"],
  ["GND", "wire", [[17, 7], [17, 28]], "ESP32 右侧 GND 到主地线"],
  ["GND", "wire", [[17, 9], [17, 28]], "ESP32 右侧第二个 GND 到主地线"],
  ["TEST_X", "bus", [[38, 5], [38, 27]], "中心敏感节点母线，尽量短、少交叉"],
  ["TEST_X", "wire", [[38, 5], [48, 5]], "到 DUT 红夹端"],
  ["GND", "wire", [[50, 5], [50, 28]], "DUT 黑夹端到主地线"],
  ["TEST_X", "wire", [[36, 11], [38, 11]], "R1 到 TEST_X"],
  ["TEST_X", "wire", [[36, 12], [38, 12]], "R2 到 TEST_X"],
  ["TEST_X", "wire", [[36, 13], [38, 13]], "R3 到 TEST_X"],
  ["TEST_X", "wire", [[36, 14], [38, 14]], "R4 到 TEST_X"],
  ["TEST_X", "wire", [[36, 16], [38, 16]], "R5 到 TEST_X"],
  ["TEST_X", "wire", [[33, 18], [38, 18]], "ADC 保护电阻到 TEST_X"],
  ["TEST_X", "wire", [[45, 19], [38, 19]], "放电 MOS 漏极到 TEST_X"],
  ["TEST_X", "wire", [[48, 13], [38, 13]], "LM393 输入到 TEST_X"],
  ["TEST_X", "wire", [[68, 17], [38, 17]], "CH1 COM 到 TEST_X，建议绝缘飞线"],
  ["TEST_X", "wire", [[68, 24], [38, 24]], "CH2 COM 到 TEST_X，建议绝缘飞线"],
  ["GPIO14_R1K", "wire", [[4, 11], [23, 11]], "GPIO14 到 R1"],
  ["GPIO27_R10K", "wire", [[4, 12], [23, 12]], "GPIO27 到 R2"],
  ["GPIO26_R100K", "wire", [[4, 13], [23, 13]], "GPIO26 到 R3"],
  ["GPIO25_R1M", "wire", [[4, 14], [23, 14]], "GPIO25 到 R4"],
  ["GPIO17_ESR_PULSE", "wire", [[17, 14], [23, 16]], "GPIO17 到 220R"],
  ["GPIO34_ADC_IN", "wire", [[4, 18], [23, 18]], "GPIO34 到 ADC 保护电阻"],
  ["GPIO16_DISCHARGE", "wire", [[17, 13], [41, 19]], "GPIO16 到 MOS 栅极"],
  ["GPIO16_DISCHARGE", "wire", [[41, 19], [41, 23]], "栅极到下拉电阻"],
  ["GND", "wire", [[43, 21], [43, 28]], "MOS 源极到地"],
  ["GND", "wire", [[41, 28], [41, 28]], "R10 下端接地"],
  ["GPIO32_LC_FREQ", "wire", [[4, 16], [48, 11]], "LM393 输出到 GPIO32"],
  ["GPIO32_LC_FREQ", "wire", [[48, 11], [50, 9]], "输出上拉节点"],
  ["LM393_VREF", "wire", [[48, 12], [56, 13], [58, 13]], "LM393 参考中点"],
  ["3V3", "wire", [[56, 11], [56, 3]], "Vref 上臂到 3V3"],
  ["3V3", "wire", [[55, 9], [55, 3]], "输出上拉到 3V3"],
  ["3V3", "wire", [[53, 11], [53, 3]], "LM393 供电到 3V3"],
  ["GND", "wire", [[48, 14], [48, 28]], "LM393 GND"],
  ["GND", "wire", [[53, 13], [53, 28]], "LM393 未用比较器输入按当前原理图接地"],
  ["GND", "wire", [[53, 14], [53, 28]], "LM393 未用比较器输入按当前原理图接地"],
  ["GND", "wire", [[58, 28], [58, 28]], "Vref 下臂接地"],
  ["I2C_SDA", "wire", [[17, 18], [27, 4]], "ESP32 D21 到 OLED SDA"],
  ["I2C_SCL", "wire", [[17, 21], [26, 4]], "ESP32 D22 到 OLED SCL"],
  ["3V3", "wire", [[25, 4], [25, 3]], "OLED VCC 到 3V3"],
  ["GND", "wire", [[24, 4], [24, 28]], "OLED GND"],
  ["I2C_SDA", "wire", [[27, 4], [22, 12]], "OLED/ADS1115 共 SDA"],
  ["I2C_SCL", "wire", [[26, 4], [22, 11]], "OLED/ADS1115 共 SCL"],
  ["3V3", "wire", [[22, 9], [22, 3]], "ADS1115 VDD"],
  ["GND", "wire", [[22, 10], [22, 28]], "ADS1115 GND"],
  ["TEST_X", "wire", [[32, 10], [38, 10]], "ADS1115 A0 到 TEST_X"],
  ["GND", "wire", [[32, 11], [32, 28]], "ADS1115 A1 到 GND"],
  ["GND", "wire", [[32, 12], [32, 28]], "ADS1115 ADDR 到 GND"],
  ["GPIO18_RELAY_CREF_IN1", "wire", [[17, 16], [69, 8]], "继电器 IN1 控制线"],
  ["GPIO19_RELAY_LREF_IN2", "wire", [[17, 17], [69, 7]], "继电器 IN2 控制线"],
  ["GND", "wire", [[69, 9], [69, 28]], "继电器 DC- 到共地"],
  ["CREF_RELAYED", "wire", [[68, 19], [62, 19]], "CH1 NO 到 Cref"],
  ["LREF_RELAYED", "wire", [[68, 26], [62, 26]], "CH2 NO 到 Lref"],
  ["GND", "wire", [[61, 28], [63, 28]], "Cref/Lref 共地端分别占相邻孔，再接入 GND 母线"],
  ["ESP32_EN", "wire", [[4, 21], [20, 21], [20, 3]], "EN 通过 R11 上拉到 3V3，若开发板已自带可不焊"],
];

function holeX(col) {
  return MARGIN + (col - 1) * HOLE_PITCH;
}

function holeY(row) {
  return MARGIN + (row - 1) * HOLE_PITCH;
}

function svgLine(points, net, width = 4, dashed = false) {
  const d = points.map(([x, y]) => `${holeX(x)},${holeY(y)}`).join(" ");
  const color = netColors[net] ?? "#6b7280";
  const dash = dashed ? 'stroke-dasharray="8 6"' : "";
  return `<polyline points="${d}" fill="none" stroke="${color}" stroke-width="${width}" stroke-linecap="round" stroke-linejoin="round" ${dash}/>`;
}

function pinCircles(component, mirrored = false) {
  return component.pins.map(([pinNo, pinName, x, y, net]) => {
    const drawX = mirrored ? BOARD_COLS + 1 - x : x;
    const color = net ? (netColors[net] ?? "#6b7280") : "#d1d5db";
    const label = `${component.ref}.${pinNo}`;
    return [
      `<circle cx="${holeX(drawX)}" cy="${holeY(y)}" r="5" fill="${color}" stroke="#ffffff" stroke-width="1.5"/>`,
      `<text x="${holeX(drawX) + 6}" y="${holeY(y) - 4}" font-size="9" fill="#111827">${label}</text>`,
      pinName ? `<text x="${holeX(drawX) + 6}" y="${holeY(y) + 7}" font-size="8" fill="#475569">${pinName}</text>` : "",
    ].join("\n");
  }).join("\n");
}

function componentBody(component, mirrored = false) {
  if (!component.x1 || !component.y1 || !component.x2 || !component.y2) {
    const firstPin = component.pins[0];
    const x = mirrored ? BOARD_COLS + 1 - firstPin[2] : firstPin[2];
    const y = firstPin[3];
    return `<text x="${holeX(x)}" y="${holeY(y) - 12}" font-size="11" font-weight="700" fill="#0f172a">${component.ref} ${component.label}</text>`;
  }
  const left = mirrored ? BOARD_COLS + 1 - component.x2 : component.x1;
  const right = mirrored ? BOARD_COLS + 1 - component.x1 : component.x2;
  const x = holeX(left) - 7;
  const y = holeY(component.y1) - 10;
  const width = holeX(right) - holeX(left) + 14;
  const height = holeY(component.y2) - holeY(component.y1) + 20;
  return [
    `<rect x="${x}" y="${y}" width="${width}" height="${height}" rx="4" fill="#f8fafc" stroke="#334155" stroke-width="1.5"/>`,
    `<text x="${x + 6}" y="${y + 15}" font-size="11" font-weight="700" fill="#0f172a">${component.ref}</text>`,
    `<text x="${x + 6}" y="${y + 29}" font-size="10" fill="#334155">${component.label}</text>`,
  ].join("\n");
}

function routeForView(route, mirrored = false) {
  const [net, type, points, note] = route;
  const adjusted = mirrored ? points.map(([x, y]) => [BOARD_COLS + 1 - x, y]) : points;
  return svgLine(adjusted, net, type === "bus" ? 6 : 3, type !== "bus");
}

function boardGrid() {
  const holes = [];
  for (let row = 1; row <= BOARD_ROWS; row += 1) {
    for (let col = 1; col <= BOARD_COLS; col += 1) {
      const major = col % 5 === 0 || row % 5 === 0;
      holes.push(`<circle cx="${holeX(col)}" cy="${holeY(row)}" r="${major ? 2.2 : 1.6}" fill="#cbd5e1"/>`);
    }
  }
  return holes.join("\n");
}

function coordinateLabels(mirrored = false) {
  const labels = [];
  for (let col = 1; col <= BOARD_COLS; col += 5) {
    const drawCol = mirrored ? BOARD_COLS + 1 - col : col;
    labels.push(`<text x="${holeX(drawCol)}" y="22" font-size="9" text-anchor="middle" fill="#64748b">X${String(col).padStart(2, "0")}</text>`);
  }
  for (let row = 1; row <= BOARD_ROWS; row += 5) {
    labels.push(`<text x="6" y="${holeY(row) + 3}" font-size="9" fill="#64748b">Y${String(row).padStart(2, "0")}</text>`);
  }
  return labels.join("\n");
}

function legend() {
  const keys = ["GND", "3V3", "5V_RELAY_MODULE", "TEST_X", "GPIO34_ADC_IN", "GPIO32_LC_FREQ", "LM393_VREF", "CREF_RELAYED", "LREF_RELAYED"];
  return keys.map((net, index) => {
    const y = 24 + index * 16;
    return `<rect x="${MARGIN + BOARD_COLS * HOLE_PITCH + 18}" y="${y - 8}" width="12" height="12" fill="${netColors[net]}"/><text x="${MARGIN + BOARD_COLS * HOLE_PITCH + 36}" y="${y + 2}" font-size="11" fill="#111827">${net}</text>`;
  }).join("\n");
}

function renderSvg({ mirrored = false, title, subtitle }) {
  const width = MARGIN * 2 + (BOARD_COLS - 1) * HOLE_PITCH + 230;
  const height = MARGIN * 2 + (BOARD_ROWS - 1) * HOLE_PITCH + 40;
  return `<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}" viewBox="0 0 ${width} ${height}">
  <rect width="100%" height="100%" fill="#ffffff"/>
  <text x="${MARGIN}" y="18" font-size="16" font-weight="700" fill="#0f172a">${title}</text>
  <text x="${MARGIN + 250}" y="18" font-size="11" fill="#475569">${subtitle}</text>
  ${coordinateLabels(mirrored)}
  ${boardGrid()}
  <rect x="${holeX(1) - 8}" y="${holeY(1) - 8}" width="${holeX(BOARD_COLS) - holeX(1) + 16}" height="${holeY(BOARD_ROWS) - holeY(1) + 16}" fill="none" stroke="#94a3b8" stroke-width="1.5"/>
  ${routes.map((route) => routeForView(route, mirrored)).join("\n")}
  ${placements.map((component) => componentBody(component, mirrored)).join("\n")}
  ${placements.map((component) => pinCircles(component, mirrored)).join("\n")}
  ${legend()}
  <text x="${MARGIN}" y="${height - 16}" font-size="11" fill="#475569">说明：虚线/细线多为绝缘飞线建议；粗线为底面母线/焊锡桥建议。实际焊接前请用万用表按接线表逐网确认。</text>
</svg>`;
}

function allPins() {
  return placements.flatMap((component) => component.pins.map(([pinNo, pinName, x, y, net]) => ({
    ref: component.ref,
    label: component.label,
    pinNo,
    pinName,
    x,
    y,
    coord: `X${String(x).padStart(2, "0")}-Y${String(y).padStart(2, "0")}`,
    net: net || "NC/空",
  })));
}

function renderCsv() {
  const header = "ref,label,pin,pin_name,coord,net\n";
  const rows = allPins().map((pin) => [
    pin.ref,
    pin.label,
    pin.pinNo,
    pin.pinName,
    pin.coord,
    pin.net,
  ].map((value) => `"${String(value).replaceAll('"', '""')}"`).join(","));
  return header + rows.join("\n") + "\n";
}

function renderWiringMarkdown() {
  const pinsByNet = new Map();
  for (const pin of allPins()) {
    if (!pinsByNet.has(pin.net)) {
      pinsByNet.set(pin.net, []);
    }
    pinsByNet.get(pin.net).push(pin);
  }
  const routeRows = routes.map(([net, type, points, note]) => {
    const coords = points.map(([x, y]) => `X${String(x).padStart(2, "0")}-Y${String(y).padStart(2, "0")}`).join(" -> ");
    return `| ${net} | ${type === "bus" ? "母线/焊锡桥" : "飞线/短线"} | ${coords} | ${note} |`;
  }).join("\n");
  const netSections = [...pinsByNet.entries()].map(([net, pins]) => {
    const items = pins.map((pin) => `- ${pin.ref}.${pin.pinNo} ${pin.pinName}：${pin.coord}`).join("\n");
    return `### ${net}\n${items}`;
  }).join("\n\n");
  return `# 74x31 洞洞板第一版布局说明

## 使用方式

1. 先看 \`perfboard-layout-top.svg\`，按顶面坐标插元件和模块排针。
2. 再看 \`perfboard-layout-bottom.svg\`，按底面视角焊母线、短线和飞线。
3. 焊完不要直接上电，先用万用表按本文件的“按网络分组孔位”逐项蜂鸣检查。
4. 本图是第一版施工布局，默认采用插件电阻、排针、端子、LM393 DIP8 或 SOP8 转 DIP 转接板、AO3400A SOT23 转接板。若你手头是裸 0603/SOP/VSSOP，建议先焊到转接板再上洞洞板。

## 关键施工原则

- 一个孔原则上只放一个元件脚或一根线头。
- \`TEST_X\` 是敏感模拟节点，走线尽量短，和继电器、5V 线保持距离。
- \`GND\` 先焊底面主母线，再把所有地线支路接到母线。
- \`5V_RELAY_MODULE\` 只给继电器模块 DC+，不能接到 \`TEST_X\`。
- 继电器触点端只用 COM/NO，NC 孔保留空着。
- U3 ADS1115 当前是可选模块区；若暂时不用 ADS1115，可以先不焊 U3 及其支线。

## 走线清单

| 网络 | 施工类型 | 孔位路径 | 说明 |
| --- | --- | --- | --- |
${routeRows}

## 按网络分组孔位

${netSections}
`;
}

function renderHtml() {
  return `<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>ESP32 LCR Tester 74x31 洞洞板布局</title>
  <style>
    body { margin: 0; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; color: #0f172a; background: #f8fafc; }
    header { padding: 18px 24px; background: #ffffff; border-bottom: 1px solid #e2e8f0; }
    main { padding: 18px 24px 32px; }
    h1 { margin: 0 0 8px; font-size: 22px; }
    p { margin: 6px 0; line-height: 1.65; }
    .links { display: flex; flex-wrap: wrap; gap: 10px; margin-top: 12px; }
    .links a { color: #0f172a; background: #e2e8f0; border-radius: 6px; padding: 8px 10px; text-decoration: none; font-size: 14px; }
    section { margin-top: 18px; background: #ffffff; border: 1px solid #e2e8f0; border-radius: 8px; overflow: hidden; }
    section h2 { margin: 0; padding: 12px 14px; font-size: 17px; background: #f1f5f9; border-bottom: 1px solid #e2e8f0; }
    object { width: 100%; height: 720px; display: block; background: #ffffff; }
    .note { font-size: 14px; color: #475569; }
  </style>
</head>
<body>
  <header>
    <h1>ESP32 LCR Tester 74x31 洞洞板布局</h1>
    <p class="note">顶面坐标从左到右为 X01-X74，从上到下为 Y01-Y31；底面图已经按实际翻面视角左右镜像。</p>
    <div class="links">
      <a href="./perfboard-layout-top.svg">打开顶面 SVG</a>
      <a href="./perfboard-layout-bottom.svg">打开底面 SVG</a>
      <a href="./perfboard-wiring.md">打开施工说明</a>
      <a href="./perfboard-pin-map.csv">打开孔位 CSV</a>
      <a href="./easyeda-net-export.json">打开 EasyEDA 网表快照</a>
    </div>
  </header>
  <main>
    <section>
      <h2>顶面元件布局</h2>
      <object data="./perfboard-layout-top.svg" type="image/svg+xml"></object>
    </section>
    <section>
      <h2>底面焊接/飞线参考</h2>
      <object data="./perfboard-layout-bottom.svg" type="image/svg+xml"></object>
    </section>
  </main>
</body>
</html>
`;
}

async function fetchEasyEdaNetExport() {
  const code = `
function pointOnSegment(px, py, line) {
  const [x1,y1,x2,y2] = line;
  const minX = Math.min(x1,x2), maxX = Math.max(x1,x2), minY = Math.min(y1,y2), maxY = Math.max(y1,y2);
  const cross = (px-x1)*(y2-y1) - (py-y1)*(x2-x1);
  return Math.abs(cross) < 0.001 && px >= minX-0.001 && px <= maxX+0.001 && py >= minY-0.001 && py <= maxY+0.001;
}
const comps = await eda.sch_PrimitiveComponent.getAll();
const wires = await eda.sch_PrimitiveWire.getAll();
const components = [];
for (const c of comps) {
  if (!c.designator) continue;
  let pins = [];
  try {
    pins = (await c.getAllPins()).map(p => {
      const touching = wires.filter(w => pointOnSegment(p.x, p.y, w.line)).map(w => w.net).filter(Boolean);
      return { no: p.pinNumber, name: p.pinName, x: p.x, y: p.y, nc: !!p.noConnected, nets: [...new Set(touching)] };
    });
  } catch (error) {
    pins = [];
  }
  components.push({ ref: c.designator, name: c.name || "", footprint: c.footprint?.name || "", x: c.x, y: c.y, pins });
}
const nets = {};
for (const c of components) {
  for (const p of c.pins) {
    for (const n of p.nets) {
      if (!nets[n]) nets[n] = [];
      nets[n].push(\`\${c.ref}.\${p.no}\${p.name && p.name !== p.no ? \`(\${p.name})\` : ""}\`);
    }
  }
}
return { exportedAt: new Date().toISOString(), components, wires: wires.map(w => ({ net: w.net, line: w.line, id: w.primitiveId })), nets };
`;
  const response = await fetch(BRIDGE_URL, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ code }),
  });
  const payload = await response.json();
  if (!payload.success) {
    throw new Error(JSON.stringify(payload));
  }
  return payload.result;
}

async function main() {
  await mkdir(OUT_DIR, { recursive: true });
  const topSvg = renderSvg({
    mirrored: false,
    title: "ESP32 LCR Tester 74x31 洞洞板顶面布局",
    subtitle: "顶面坐标：从左到右 X01-X74，从上到下 Y01-Y31。",
  });
  const bottomSvg = renderSvg({
    mirrored: true,
    title: "ESP32 LCR Tester 74x31 洞洞板底面焊接视图",
    subtitle: "底面实际翻面视角：左右已镜像，仍用顶面坐标标注原始孔位。",
  });
  await writeFile(path.join(OUT_DIR, "perfboard-layout-top.svg"), topSvg, "utf8");
  await writeFile(path.join(OUT_DIR, "perfboard-layout-bottom.svg"), bottomSvg, "utf8");
  await writeFile(path.join(OUT_DIR, "perfboard-layout.html"), renderHtml(), "utf8");
  await writeFile(path.join(OUT_DIR, "perfboard-pin-map.csv"), renderCsv(), "utf8");
  await writeFile(path.join(OUT_DIR, "perfboard-wiring.md"), renderWiringMarkdown(), "utf8");
  try {
    const exportData = await fetchEasyEdaNetExport();
    await writeFile(path.join(OUT_DIR, "easyeda-net-export.json"), JSON.stringify(exportData, null, 2), "utf8");
  } catch (error) {
    const fallback = { exportedAt: new Date().toISOString(), warning: `EasyEDA bridge export failed: ${error.message}` };
    await writeFile(path.join(OUT_DIR, "easyeda-net-export.json"), JSON.stringify(fallback, null, 2), "utf8");
  }
}

await main();
