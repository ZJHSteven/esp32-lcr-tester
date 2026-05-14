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

const IP_STORAGE_KEY = "esp32-lcr-tester-ip";
const DEFAULT_ESP32_IP = "192.168.4.1";

/*
  页面初始化时先恢复上次填写的 ESP32 IP。
  说明：
  - Web 前端运行在电脑本地，ESP32 是另一个局域网设备。
  - 每次 ESP32 加入手机热点后，IP 可能变化；用户可以看串口 `web_status` 后手动填写。
  - localStorage 只保存 IP，不保存 WiFi 密码。
*/
ipInput.value = localStorage.getItem(IP_STORAGE_KEY) || ipInput.value || DEFAULT_ESP32_IP;

function apiBase() {
  const ip = ipInput.value.trim().replace(/^https?:\/\//, "").replace(/\/$/, "");
  if (!ip) {
    throw new Error("请先填写 ESP32 IP");
  }
  return `http://${ip}`;
}

function saveIp() {
  localStorage.setItem(IP_STORAGE_KEY, ipInput.value.trim());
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

async function fetchJson(endpoint) {
  const response = await fetch(`${apiBase()}${endpoint}`, { method: "GET" });
  if (!response.ok) {
    throw new Error(`HTTP ${response.status}`);
  }
  return response.json();
}

async function refreshRecords({ writeLog = false } = {}) {
  const records = await fetchJson("/api/records");
  renderRecords(records);
  if (writeLog) {
    appendLog("/api/records", records);
  }
  return records;
}

function isMeasurementEndpoint(endpoint) {
  return endpoint.startsWith("/api/measure/");
}

async function callEndpoint(endpoint) {
  statusText.textContent = "请求中";
  statusText.className = "";
  saveIp();

  try {
    const data = await fetchJson(endpoint);
    statusText.textContent = "完成";
    renderMeasurement(data);
    if (endpoint === "/api/records") {
      renderRecords(data);
    } else if (isMeasurementEndpoint(endpoint)) {
      await refreshRecords();
    }
    appendLog(endpoint, data);
  } catch (error) {
    statusText.textContent = `失败：${error.message}`;
    statusText.className = "error";
    appendLog(endpoint, { error: error.message });
  }
}

ipInput.addEventListener("change", saveIp);
ipInput.addEventListener("blur", saveIp);
ipInput.addEventListener("keydown", (event) => {
  if (event.key === "Enter") {
    callEndpoint("/api/status");
  }
});

document.querySelectorAll("[data-endpoint]").forEach((button) => {
  button.addEventListener("click", () => callEndpoint(button.dataset.endpoint));
});

document.querySelector("#refreshRecords").addEventListener("click", () => callEndpoint("/api/records"));
document.querySelector("#clearLog").addEventListener("click", () => {
  logView.textContent = "";
});

callEndpoint("/api/status");
