/*
  文件作用：
  - 电脑端前端调试页面逻辑。
  - 用户只需要填写 ESP32 IP，然后点击按钮，页面会调用 ESP32 HTTP API。
  - 这里不保存 WiFi 密码，不参与 ESP32 配网，只负责显示后端返回结果。
*/

const ipInput = document.querySelector("#ipInput");
const statusText = document.querySelector("#statusText");
const resultView = document.querySelector("#resultView");
const recordsView = document.querySelector("#recordsView");
const logView = document.querySelector("#logView");

function apiBase() {
  const ip = ipInput.value.trim().replace(/^https?:\/\//, "").replace(/\/$/, "");
  return `http://${ip}`;
}

function appendLog(title, data) {
  const now = new Date().toLocaleTimeString();
  logView.textContent = `[${now}] ${title}\n${JSON.stringify(data, null, 2)}\n\n${logView.textContent}`;
}

function metric(label, value) {
  return `<div class="metric"><span>${label}</span><strong>${value ?? "-"}</strong></div>`;
}

function renderMeasurement(data) {
  if (Array.isArray(data)) {
    resultView.innerHTML = metric("记录数量", data.length);
    return;
  }

  if (data.records && !data.type) {
    resultView.innerHTML = [
      metric("模式", data.wifiMode),
      metric("IP", data.ip),
      metric("STA 已连接", data.stationConnected ? "是" : "否"),
      metric("记录数量", data.records.length),
    ].join("");
    renderRecords(data.records);
    return;
  }

  resultView.innerHTML = [
    metric("类型", data.type),
    metric("数值", `${Number(data.value || 0).toFixed(4)} ${data.unit || ""}`),
    metric("状态", data.status),
    metric("频率", `${Number(data.frequencyHz || 0).toFixed(2)} Hz`),
    metric("ESR 趋势", data.esrLevel),
    metric("ESR 脉冲", `${Number(data.esrPulseMilliVolts || 0).toFixed(1)} mV`),
  ].join("");
}

function renderRecords(records) {
  if (!records || records.length === 0) {
    recordsView.innerHTML = `<p>暂无记录</p>`;
    return;
  }

  recordsView.innerHTML = records
    .map((item) => {
      const value = `${Number(item.value || 0).toFixed(4)} ${item.unit || ""}`;
      return `<div class="record-row"><strong>${item.type}</strong><span>${value} · ${item.status} · ESR ${item.esrLevel}</span></div>`;
    })
    .join("");
}

async function callEndpoint(endpoint) {
  statusText.textContent = "请求中";
  statusText.className = "";

  try {
    const response = await fetch(`${apiBase()}${endpoint}`, { method: "GET" });
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    const data = await response.json();
    statusText.textContent = "完成";
    renderMeasurement(data);
    if (endpoint === "/api/records") {
      renderRecords(data);
    }
    appendLog(endpoint, data);
  } catch (error) {
    statusText.textContent = `失败：${error.message}`;
    statusText.className = "error";
    appendLog(endpoint, { error: error.message });
  }
}

document.querySelectorAll("[data-endpoint]").forEach((button) => {
  button.addEventListener("click", () => callEndpoint(button.dataset.endpoint));
});

document.querySelector("#refreshRecords").addEventListener("click", () => callEndpoint("/api/records"));
document.querySelector("#clearLog").addEventListener("click", () => {
  logView.textContent = "";
});

callEndpoint("/api/status");
