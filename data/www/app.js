(() => {
"use strict";

const $ = (s, r = document) => r.querySelector(s);
const $$ = (s, r = document) => [...r.querySelectorAll(s)];
const esc = s => String(s ?? "").replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
const fmt = (v, d = 1) => Number.isFinite(v) ? v.toFixed(d) : "—";
const now = () => Date.now();

const COLORS = {
  boiler: "#ff6a2b", supply: "#ffb020", return: "#2f9dff", out: "#4cc9f0", room: "#37d67a",
  gas: "#ff3d5a", pump: "#63c7ff", ok: "#37d67a", warn: "#ffc247", danger: "#ff4d5e",
  acid: "#b8f24a", magenta: "#ff4fa3", copper: "#c97b4a", steel: "#8fa6bf"
};

const I18N = {
  ru: {
    overview: "Обзор", control: "Управление", profiles: "Профили", config: "Конфиг", net: "Сеть", ota: "OTA", system: "Система",
    quick: "Быстрый пульт", live: "живо", demo: "Демо-котельная", demoNote: "Данные симулируются. Подключите устройство для реального управления.",
    connect: "Подключить устройство", login: "Вход", user: "Логин", pass: "Пароль", enter: "Войти", logout: "Выйти",
    room: "Комната", boiler: "Котёл", supply: "Подача", return: "Обратка", outdoor: "Улица", target: "Цель",
    gas: "Газ", pump: "Насос", on: "вкл", off: "выкл", permit: "Допуск", faults: "Аварии", none: "нет",
    mode: "Режим", setpoint: "Уставка комнаты", coolSet: "Уставка теплоносителя", ttl: "TTL, с", hyst: "Гистерезис",
    minOn: "Мин. ON, с", minOff: "Мин. OFF, с", lag: "Выбег насоса, с", kp: "PI Kp", ti: "PI Ti, с", wk: "Погодный k",
    stop: "STOP", ack: "Квитировать", clear: "Снять оверрайд", apply: "Применить", save: "Сохранить", cancel: "Отмена",
    search: "Поиск", sort: "Сортировка", filter: "Фильтр", all: "Все", name: "Название", asc: "По возрастанию", desc: "По убыванию",
    create: "Создать", edit: "Изменить", del: "Удалить", duplicate: "Дублировать", undo: "Отменить", deleted: "Удалено",
    export: "Экспорт", import: "Импорт", reset: "Заводской сброс", confirmReset: "Введите СБРОС для подтверждения",
    scan: "Сканировать", scanning: "Сканирование…", saveWifi: "Сохранить Wi-Fi", ssid: "SSID", dhcp: "DHCP", ip: "IP", mask: "Маска", gw: "Шлюз", host: "Hostname",
    upload: "Прошить", firmware: "Образ .bin", signature: "Подпись .sig", maintNeed: "Нужен режим MAINTENANCE: двойное нажатие кнопки на устройстве.",
    keys: "Ключей", maxImage: "Макс. образ", phase: "Фаза", pending: "Не подтверждён", attempts: "Попытки", health: "Здоровье",
    sound: "Звук", lang: "Язык", uptime: "Наработка", heap: "Heap", sessions: "Сессии", cycles: "Циклы", hours: "Часы",
    chart: "Температуры", timeline: "Реле за последние 60 тактов", scenarios: "Сценарии", cold: "Холодный старт", sensorFail: "Отказ датчика", mainsFail: "Потеря 220 В", overheat: "Перегрев", welded: "Залипание реле",
    saved: "Сохранено", sent: "Отправлено", error: "Ошибка", copied: "Скопировано", profileApplied: "Профиль применён",
    bulk: "Выбрано", deleteSel: "Удалить выбранные", drag: "Перетащите для порядка", details: "Подробности", close: "Закрыть",
    connected: "Подключено", disconnected: "Нет связи", ws: "WS", polling: "опрос", version: "Версия", chip: "Чип", flash: "Flash", psram: "PSRAM",
    sd: "SD", records: "Записи", errors: "Ошибки", rssi: "RSSI", reconnects: "Реконнекты", ap: "Точка доступа", clients: "Клиенты", mdns: "mDNS",
    changePass: "Смените пароль", newPass: "Новый пароль", oldPass: "Текущий пароль", passChanged: "Пароль изменён, войдите снова",
    noData: "Нет данных", waiting: "Ожидание данных…", demoLogin: "Демо без пароля", deviceLogin: "Пароль admin из Serial",
    selectAll: "Выбрать все", clearSel: "Снять выбор", applySel: "Применить выбранный", resetView: "Сбросить вид"
  },
  en: {
    overview: "Overview", control: "Control", profiles: "Profiles", config: "Config", net: "Network", ota: "OTA", system: "System",
    quick: "Quick panel", live: "live", demo: "Demo boiler room", demoNote: "Simulated data. Connect a device for real control.",
    connect: "Connect device", login: "Sign in", user: "User", pass: "Password", enter: "Enter", logout: "Logout",
    room: "Room", boiler: "Boiler", supply: "Supply", return: "Return", outdoor: "Outdoor", target: "Target",
    gas: "Gas", pump: "Pump", on: "on", off: "off", permit: "Permit", faults: "Faults", none: "none",
    mode: "Mode", setpoint: "Room setpoint", coolSet: "Coolant setpoint", ttl: "TTL, s", hyst: "Hysteresis",
    minOn: "Min ON, s", minOff: "Min OFF, s", lag: "Pump lag, s", kp: "PI Kp", ti: "PI Ti, s", wk: "Weather k",
    stop: "STOP", ack: "Acknowledge", clear: "Clear override", apply: "Apply", save: "Save", cancel: "Cancel",
    search: "Search", sort: "Sort", filter: "Filter", all: "All", name: "Name", asc: "Ascending", desc: "Descending",
    create: "Create", edit: "Edit", del: "Delete", duplicate: "Duplicate", undo: "Undo", deleted: "Deleted",
    export: "Export", import: "Import", reset: "Factory reset", confirmReset: "Type RESET to confirm",
    scan: "Scan", scanning: "Scanning…", saveWifi: "Save Wi-Fi", ssid: "SSID", dhcp: "DHCP", ip: "IP", mask: "Mask", gw: "Gateway", host: "Hostname",
    upload: "Flash", firmware: "Image .bin", signature: "Signature .sig", maintNeed: "MAINTENANCE required: double-press the device button.",
    keys: "Keys", maxImage: "Max image", phase: "Phase", pending: "Unconfirmed", attempts: "Attempts", health: "Health",
    sound: "Sound", lang: "Language", uptime: "Uptime", heap: "Heap", sessions: "Sessions", cycles: "Cycles", hours: "Hours",
    chart: "Temperatures", timeline: "Relays, last 60 ticks", scenarios: "Scenarios", cold: "Cold start", sensorFail: "Sensor fail", mainsFail: "Mains loss", overheat: "Overheat", welded: "Relay welded",
    saved: "Saved", sent: "Sent", error: "Error", copied: "Copied", profileApplied: "Profile applied",
    bulk: "Selected", deleteSel: "Delete selected", undo: "Undo", drag: "Drag to reorder", details: "Details", close: "Close",
    connected: "Connected", disconnected: "Offline", ws: "WS", polling: "polling", version: "Version", chip: "Chip", flash: "Flash", psram: "PSRAM",
    sd: "SD", records: "Records", errors: "Errors", rssi: "RSSI", reconnects: "Reconnects", ap: "Access point", clients: "Clients", mdns: "mDNS",
    changePass: "Change password", newPass: "New password", oldPass: "Current password", passChanged: "Password changed, sign in again",
    noData: "No data", waiting: "Waiting for data…", demoLogin: "Demo, no password", deviceLogin: "admin password from Serial",
    selectAll: "Select all", clearSel: "Clear selection", applySel: "Apply selected", resetView: "Reset view"
  }
};

const MODES = ["AUTO", "MANUAL", "OFF", "SUMMER"];
const FSM = ["BOOT","SELFTEST","STANDBY","PUMP_LEAD","HEAT_ON","PUMP_LAG","PUMP_EXERCISE","FROST","FAULT","MAINT","OTA","PWR_FAIL","OFF_SUMMER"];
const FAULT_INFO = {
  E_BOILER_OVERTEMP: { sev: "bad", ru: "Перегрев котла", en: "Boiler overheat", hint: "Latch. Снимается только при T ниже порога и локальным квитированием." },
  E_SENSOR_BOILER: { sev: "bad", ru: "Датчик котла", en: "Boiler sensor", hint: "Газ закрыт. Проверьте шину 1-Wire, питание датчика, CRC." },
  E_CROSSCHECK: { sev: "bad", ru: "Расхождение подачи и котла", en: "Supply/boiler mismatch", hint: "Подача сильно горячее котла. Проверьте монтаж датчиков и циркуляцию." },
  E_NO_FLOW: { sev: "bad", ru: "Нет расхода", en: "No flow", hint: "ΔT вне диапазона или скорость роста слишком высокая. Насос/воздух/кран." },
  E_HEARTBEAT_LOST: { sev: "bad", ru: "Потеря heartbeat", en: "Heartbeat lost", hint: "Задача управления не отвечает. Требуется перезагрузка." },
  E_CONFIG_CORRUPT: { sev: "warn", ru: "Конфиг повреждён", en: "Config corrupt", hint: "Загружены дефолты. Импортируйте корректный конфиг." },
  E_RELAY_NO_EFFECT: { sev: "bad", ru: "Реле без эффекта", en: "Relay no effect", hint: "Нет роста температуры после запроса тепла." },
  E_RELAY_WELDED: { sev: "bad", ru: "Залипание реле", en: "Relay welded", hint: "Контакт замкнут при команде разомкнуть. Сервис." },
  E_NO_FLAME: { sev: "warn", ru: "Нет пламени", en: "No flame", hint: "ЭДС термогенератора ниже порога. Запальник погас." },
  E_DIAG_ABSENT: { sev: "warn", ru: "Нет ADS1115", en: "ADS1115 absent", hint: "Диагностика контакта недоступна при diag.required=true." },
  E_SAFETY_MISMATCH: { sev: "bad", ru: "Нарушение безопасности", en: "Safety mismatch", hint: "Монитор принудительно разомкнул реле. Перезагрузка." },
  E_ROOM_ALL_LOST: { sev: "warn", ru: "Все датчики комнаты потеряны", en: "All room sensors lost", hint: "Переход на уставку теплоносителя." },
  E_RETURN_LOW: { sev: "warn", ru: "Низкая обратка", en: "Low return", hint: "Риск конденсации в стальном котле." },
  E_CONTACT_DEGRADED: { sev: "warn", ru: "Деградация контакта", en: "Contact degraded", hint: "Падение на контакте выросло. Плановый сервис." }
};

const QUICK = [
  { key: "room_setpoint", kind: "control", type: "range", min: 5, max: 30, step: .5, label: "setpoint", unit: "°C" },
  { key: "cool_setpoint", kind: "control", type: "range", min: 33, max: 85, step: 1, label: "coolSet", unit: "°C" },
  { key: "mode", kind: "control", type: "select", options: MODES, label: "mode" },
  { key: "ttl_s", kind: "control", type: "number", min: 0, max: 86400, step: 60, label: "ttl", unit: "s" },
  { key: "cool.hyst", kind: "config", type: "range", min: 2, max: 15, step: .5, label: "hyst", unit: "K" },
  { key: "relay.min_on", kind: "config", type: "number", min: 60, max: 1200, step: 30, label: "minOn", unit: "s" },
  { key: "relay.min_off", kind: "config", type: "number", min: 60, max: 1800, step: 30, label: "minOff", unit: "s" },
  { key: "pump.lag", kind: "config", type: "range", min: 0, max: 1800, step: 30, label: "lag", unit: "s" },
  { key: "room.pi.kp", kind: "config", type: "range", min: 0, max: 50, step: .5, label: "kp" },
  { key: "room.pi.ti", kind: "config", type: "number", min: 60, max: 14400, step: 60, label: "ti", unit: "s" },
  { key: "weather.k", kind: "config", type: "range", min: 0, max: 3, step: .05, label: "wk" }
];

const SEED_PROFILES = [
  { id: "p-comfort", name: "Комфорт", note: "День, occupied", mode: "AUTO", room: 22, cool: 55, ttl: 0, hyst: 5, minOn: 300, minOff: 300, lag: 300, tags: ["день", "дом"] },
  { id: "p-night", name: "Ночь", note: "Снижение −3 K", mode: "AUTO", room: 19, cool: 50, ttl: 28800, hyst: 5, minOn: 300, minOff: 300, lag: 300, tags: ["ночь"] },
  { id: "p-eco", name: "Эконом", note: "Отъезд, мягкое поддержание", mode: "AUTO", room: 16, cool: 45, ttl: 0, hyst: 6, minOn: 300, minOff: 420, lag: 240, tags: ["отъезд"] },
  { id: "p-frost", name: "Мороз", note: "Приоритет антизамерзания", mode: "MANUAL", room: 8, cool: 45, ttl: 0, hyst: 4, minOn: 300, minOff: 300, lag: 300, tags: ["зима", "аварийный"] },
  { id: "p-service", name: "Сервис", note: "Летний режим, насос упражняется", mode: "SUMMER", room: 22, cool: 33, ttl: 0, hyst: 5, minOn: 300, minOff: 300, lag: 0, tags: ["лето", "сервис"] }
];

const S = {
  mode: "demo", route: "overview", lang: localStorage.getItem("heat.lang") || "ru",
  sound: localStorage.getItem("heat.sound") !== "0", csrf: null, mustChange: false,
  info: null, state: null, control: null, config: {}, configDraft: null, net: null, wifi: null, scan: null,
  ota: null, health: null, metrics: null, history: [], ws: null, wsOk: false,
  profiles: loadProfiles(), selected: new Set(), profileQuery: "", profileSort: "order", profileFilter: "all",
  configQuery: "", configGroup: "all", configSort: "key",
  drawer: null, modal: null, toasts: [], quick: {}, quickDirty: {}, interacting: false,
  otaFile: null, otaSig: null, otaProgress: 0, uploading: false,
  demo: null, tick: 0
};

function t(k) { return (I18N[S.lang] && I18N[S.lang][k]) || I18N.ru[k] || k; }
function loadProfiles() {
  try { const p = JSON.parse(localStorage.getItem("heat.profiles") || "null"); if (Array.isArray(p) && p.length) return p; } catch {}
  return SEED_PROFILES.map((p, i) => ({ ...p, order: i }));
}
function saveProfiles() { localStorage.setItem("heat.profiles", JSON.stringify(S.profiles)); }

function toast(msg, kind = "ok", undo = null) {
  const id = Math.random().toString(36).slice(2);
  S.toasts.push({ id, msg, kind, undo });
  renderToasts();
  setTimeout(() => { S.toasts = S.toasts.filter(x => x.id !== id); renderToasts(); }, undo ? 8000 : 4200);
}

let AC = null;
function audio() { if (!AC) { try { AC = new (window.AudioContext || window.webkitAudioContext)(); } catch {} } return AC; }
function blip(freq = 660, dur = .05, gain = .04, type = "triangle") {
  if (!S.sound) return; const ac = audio(); if (!ac) return;
  if (ac.state === "suspended") ac.resume();
  const o = ac.createOscillator(), g = ac.createGain();
  o.type = type; o.frequency.value = freq; g.gain.value = gain;
  o.connect(g); g.connect(ac.destination);
  const t0 = ac.currentTime; g.gain.setValueAtTime(gain, t0); g.gain.exponentialRampToValueAtTime(.0001, t0 + dur);
  o.start(t0); o.stop(t0 + dur + .02);
}
function click() { blip(720, .04, .03); }
function alarm() { blip(330, .12, .06, "square"); setTimeout(() => blip(220, .16, .06, "square"), 150); }
setInterval(() => {
  const f = S.state?.faults || [];
  if (f.some(x => FAULT_INFO[x]?.sev === "bad")) alarm();
}, 4000);

async function api(path, { method = "GET", body, headers = {}, raw = false } = {}) {
  const h = { Accept: "application/json", ...headers };
  if (S.csrf && method !== "GET") h["X-CSRF-Token"] = S.csrf;
  let b = body;
  if (body && !raw && !(body instanceof FormData)) { h["Content-Type"] = "application/json"; b = JSON.stringify(body); }
  const res = await fetch("/api/v1" + path, { method, headers: h, body: b, credentials: "same-origin" });
  if (res.status === 401) { S.csrf = null; render(); throw Object.assign(new Error("E_AUTH"), { code: "E_AUTH", status: 401 }); }
  if (!res.ok) {
    let e = { code: "E_HTTP", message: res.statusText };
    try { e = await res.json(); } catch {}
    throw Object.assign(new Error(e.message || e.code), { code: e.code, status: res.status });
  }
  if (res.status === 204) return null;
  const ct = res.headers.get("content-type") || "";
  return ct.includes("json") ? res.json() : res.text();
}

function pushHistory(s) {
  S.history.push({ t: now(), tb: s.t_boiler, ts: s.t_supply, tr: s.t_return, tout: s.t_out, room: s.t_room, gas: !!s.gas, pump: !!s.pump });
  if (S.history.length > 240) S.history.shift();
}

function initDemo() {
  S.demo = {
    tw: 20, room: 16, out: -5, gas: false, pump: false, gasOn: 0, gasOff: 0, pumpOn: 0,
    faults: new Set(), boilerOk: true, mains: true, welded: false, mode: "AUTO",
    roomSp: 22, coolSp: 55, ttl: 0, cfg: { "cool.hyst": 5, "relay.min_on": 300, "relay.min_off": 300, "pump.lag": 300, "room.pi.kp": 10, "room.pi.ti": 1500, "weather.k": 1 },
    trim: 0, cycGas: 1284, cycPump: 932, hGas: 412.6, hPump: 690.2, fsm: 4, permit: true
  };
  S.config = {
    "cfg.version": 1, "ctrl.mode": "AUTO", "ctrl.source": "ROOM", "room.setpoint": 22, "room.hyst": .3,
    "room.pi.kp": 10, "room.pi.ti": 1500, "room.pi.sample": 60, "room.pi.deadband": .2, "room.pi.trim": 15,
    "room.fallback": "COOLANT_FIXED", "cool.setpoint": 55, "cool.hyst": 5, "cool.min": 33, "cool.max": 80,
    "cool.alarm": 87, "cool.alarm_clear": 75, "cool.min_maintain_always": false, "inner.mode": "HYST", "inner.period": 1200,
    "relay.min_on": 300, "relay.min_off": 300, "relay.max_starts_h": 6, "pump.lead": 60, "pump.lag": 300,
    "pump.exercise_s": 30, "pump.exercise_d": 7, "weather.enabled": true, "weather.base": 33, "weather.k": 1,
    "weather.ref": 0, "weather.tau": 1800, "weather.stale": 3600, "weather.sp_hyst": 2, "frost.enabled": true,
    "frost.on": 5, "frost.hyst": 2, "frost.target": 45, "sensor.ow_period": 5, "sensor.ow_retry": 3,
    "sensor.boiler_fail_tries": 3, "sensor.stuck_timeout": 1800, "sensor.stale_room": 900, "cross.delta": 15,
    "cross.delay": 120, "flow.dt_low": 2, "flow.dt_high": 30, "flow.rate": 3, "flow.settle_pump": 300,
    "flow.settle_burn": 180, "diag.ne_dT": 3, "diag.ne_t": 300, "diag.v_closed_max": 20, "diag.v_open_min": 150,
    "diag.emf_flame_min": 250, "diag.emf_delay": 60, "diag.contact_base": 8, "diag.contact_warn_x": 2, "diag.required": false
  };
  S.configDraft = { ...S.config };
  S.control = { mode: "AUTO", room_setpoint: 22, cool_setpoint: 55, cool_target: 38, fsm: 4, gas: false, pump: false, permit: true, permit_mask: 0, override_active: false, override_left_s: 0, maint_left_s: 0, faults: [] };
  S.net = { sta: "disconnected", ip: "", rssi: -62, ap: true, ap_ssid: "ESP32Heat-A1B2", ap_ip: "192.168.4.1", ap_clients: 1, mdns: "esp32heat.local" };
  S.wifi = { ssid: "HomeIoT", pass: "***", dhcp: true, ip: "192.168.1.50", mask: "255.255.255.0", gw: "192.168.1.1", hostname: "esp32heat" };
  S.scan = { busy: false, results: [{ ssid: "HomeIoT", rssi: -58, secure: true }, { ssid: "HomeIoT_5G", rssi: -66, secure: true }, { ssid: "Neighbor", rssi: -81, secure: true }, { ssid: "Guest", rssi: -88, secure: false }] };
  S.ota = { phase: 0, received: 0, expected: 0, pending: false, attempts: 0, max_attempts: 3, health_confirmed: true, health_ticks: 10, pubkeys: 1, max_image_size: 4194304, restart_pending: false, rolled_back: false };
  S.info = { device_id: "A1B2", name: "ESP32Heat", fw_version: "0.1.0-p1h", api_version: "v1", chip: "ESP32-S3", cores: 2, freq_mhz: 240, flash_mb: 16, psram_mb: 8, reset_reason: 1, uptime_s: 3723, build_date: "demo" };
  S.health = { ok: true, faults: [], sd: "ok", heap_free: 142000, heap_min: 118000 };
  S.metrics = { heap_free: 142000, heap_min: 118000, psram_free: 6200000, wifi_rssi: -62, wifi_reconnects: 2, sd_errors: 0, relay_gas_cycles: 1284, relay_pump_cycles: 932, relay_gas_hours: 412.6, relay_pump_hours: 690.2, sessions: 1 };
  S.quick = { room_setpoint: 22, cool_setpoint: 55, mode: "AUTO", ttl_s: 0, ...S.demo.cfg };
  demoTick();
}

function demoTick() {
  const d = S.demo; if (!d) return;
  const cfg = d.cfg;
  const target = clamp((cfg["weather.base"] || 33) + (cfg["weather.k"] || 1) * Math.max(0, -(d.out)) + d.trim, 33, 80);
  const hyst = cfg["cool.hyst"] || 5;
  const demand = d.boilerOk && d.mains && !d.faults.has("E_BOILER_OVERTEMP") && !d.faults.has("E_RELAY_WELDED") &&
    (d.mode === "AUTO" || d.mode === "MANUAL") && (d.tw < target - hyst / 2 || (d.gas && d.tw < target + hyst / 2));
  const t = now() / 1000;
  if (demand && !d.gas && t - d.gasOff >= (cfg["relay.min_off"] || 300)) { d.gas = true; d.gasOn = t; d.cycGas++; }
  if (!demand && d.gas && t - d.gasOn >= (cfg["relay.min_on"] || 300)) { d.gas = false; d.gasOff = t; }
  if (d.welded) d.gas = true;
  d.pump = d.gas || (t - d.gasOff < (cfg["pump.lag"] || 300)) || d.faults.has("E_NO_FLOW") === false && d.gas;
  if (!d.mains) { d.gas = false; d.pump = false; }
  const qRad = d.pump ? 250 * Math.max(0, d.tw - d.room) : 0;
  const qIn = d.gas ? 20000 : 0;
  d.tw += (qIn - qRad - 50 * (d.tw - 25)) / 418600;
  d.room += (qRad - 150 * (d.room - d.out)) / 1e7;
  if (d.tw >= 87) d.faults.add("E_BOILER_OVERTEMP");
  if (!d.boilerOk) d.faults.add("E_SENSOR_BOILER"); else d.faults.delete("E_SENSOR_BOILER");
  if (!d.mains) d.faults.add("E_HEARTBEAT_LOST"); else d.faults.delete("E_HEARTBEAT_LOST");
  if (d.welded) d.faults.add("E_RELAY_WELDED"); else d.faults.delete("E_RELAY_WELDED");
  d.hGas += d.gas ? 1 / 3600 : 0; d.hPump += d.pump ? 1 / 3600 : 0;
  const err = d.roomSp - d.room; d.trim = clamp(d.trim + err * .002, -15, 15);
  S.state = {
    ts: Math.floor(t), fsm: d.faults.size ? 8 : d.gas ? 4 : d.pump ? 5 : 2,
    t_boiler: d.tw, t_supply: d.tw - .5, t_return: d.tw - qRad / 628, t_out: d.out, t_room: d.room,
    cool_target: target, pi_trim: d.trim, gas: d.gas, pump: d.pump, mains: d.mains,
    permit: !d.faults.size && d.mains && d.boilerOk, permit_mask: d.faults.size ? 1 : 0,
    diag_available: true, flame: d.mains, emf_mv: d.mains ? 420 : 0, v_contact_mv: d.gas ? 7.4 : 410,
    gas_cycles: d.cycGas, pump_cycles: d.cycPump, gas_hours: d.hGas, pump_hours: d.hPump, maint_left_s: d.mode === "MAINT" ? 1740 : 0,
    faults: [...d.faults]
  };
  S.control = { mode: d.mode, room_setpoint: d.roomSp, cool_setpoint: d.coolSp, cool_target: target, fsm: S.state.fsm, gas: d.gas, pump: d.pump, permit: S.state.permit, permit_mask: S.state.permit_mask, override_active: d.ttl > 0, override_left_s: d.ttl, maint_left_s: S.state.maint_left_s, faults: S.state.faults };
  S.health = { ok: !d.faults.size, faults: S.state.faults, sd: "ok", heap_free: 142000 - Math.floor(Math.random() * 2000), heap_min: 118000 };
  S.metrics = { ...S.metrics, relay_gas_cycles: d.cycGas, relay_pump_cycles: d.cycPump, relay_gas_hours: d.hGas, relay_pump_hours: d.hPump, heap_free: S.health.heap_free };
  S.info.uptime_s++;
  pushHistory(S.state);
}

async function detectDevice() {
  try {
    const ctl = new AbortController(); const to = setTimeout(() => ctl.abort(), 1500);
    const r = await fetch("/api/v1/system/info", { signal: ctl.signal, credentials: "same-origin" });
    clearTimeout(to);
    if (r.ok || r.status === 401) { S.mode = "device"; return; }
  } catch {}
  S.mode = "demo"; initDemo();
}

async function loadDevice() {
  try {
    const [info, state, control, config, net, wifi, ota, health, metrics] = await Promise.all([
      api("/system/info"), api("/state"), api("/control"), api("/config"), api("/net/status"),
      api("/net/wifi"), api("/ota/status"), api("/system/health"), api("/system/metrics")
    ]);
    S.info = info; S.state = state; S.control = control; S.config = config; S.configDraft = { ...config };
    S.net = net; S.wifi = wifi; S.ota = ota; S.health = health; S.metrics = metrics;
    S.quick = { room_setpoint: control.room_setpoint, cool_setpoint: control.cool_setpoint, mode: control.mode, ttl_s: 0, ...pickConfig(config) };
    pushHistory(state); render();
  } catch (e) { if (e.code !== "E_AUTH") toast(e.message, "bad"); }
}
function pickConfig(c) { const o = {}; QUICK.filter(q => q.kind === "config").forEach(q => o[q.key] = c[q.key]); return o; }

function connectWS() {
  if (S.mode !== "device" || !S.csrf) return;
  try {
    const url = (location.protocol === "https:" ? "wss://" : "ws://") + location.host + "/api/v1/ws";
    const ws = new WebSocket(url); S.ws = ws;
    ws.onopen = () => { S.wsOk = true; renderTop(); };
    ws.onmessage = ev => {
      try {
        const m = JSON.parse(ev.data);
        if (m.type === "state") { S.state = m.data; pushHistory(m.data); renderDynamic(); }
        if (m.type === "event") { toast(`${m.data.code}: ${m.data.state}`, m.data.state === "active" ? "warn" : "ok"); renderDynamic(); }
      } catch {}
    };
    ws.onclose = () => { S.wsOk = false; S.ws = null; renderTop(); setTimeout(connectWS, 5000); };
    ws.onerror = () => { try { ws.close(); } catch {} };
  } catch {}
}

async function pollDevice() {
  if (S.mode !== "device" || !S.csrf) return;
  try {
    if (!S.wsOk) { S.state = await api("/state"); pushHistory(S.state); }
    if (S.tick % 5 === 0) { S.control = await api("/control"); S.health = await api("/system/health"); S.metrics = await api("/system/metrics"); }
    if (S.tick % 15 === 0) { S.net = await api("/net/status"); S.ota = await api("/ota/status"); S.info = await api("/system/info"); }
    renderDynamic();
  } catch (e) { if (e.code === "E_AUTH") { S.csrf = null; render(); } }
}

function gaugeGeom(v, min, max) {
  const finite = Number.isFinite(v);
  const val = finite ? clamp(v, min, max) : min;
  const p = (val - min) / (max - min);
  const a0 = -210, a1 = 30, a = a0 + (a1 - a0) * p;
  const rad = d => d * Math.PI / 180, cx = 100, cy = 100, r = 78;
  const pt = (ang, rr = r) => [cx + rr * Math.cos(rad(ang)), cy + rr * Math.sin(rad(ang))];
  const arc = (s, e, rr = r) => {
    const [x0, y0] = pt(s, rr), [x1, y1] = pt(e, rr);
    return `M${x0.toFixed(2)} ${y0.toFixed(2)} A${rr} ${rr} 0 ${e - s > 180 ? 1 : 0} 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`;
  };
  const [nx, ny] = pt(a, r - 14);
  return { val, finite, full: arc(a0, a1), part: arc(a0, Math.max(a0 + 0.01, a)), nx, ny };
}

function gauge(value, min, max, label, color) {
  const g = gaugeGeom(value, min, max);
  const num = g.finite ? fmt(g.val) : "—";
  const op = g.finite ? "1" : "0.25";
  return `<svg class="gauge" viewBox="0 0 200 150" data-gauge="1" role="img" aria-label="${esc(label)}">
    <defs><linearGradient id="gg" x1="0" y1="1" x2="1" y2="0"><stop offset="0" stop-color="${COLORS.pump}"/><stop offset=".5" stop-color="#ffb020"/><stop offset="1" stop-color="${COLORS.danger}"/></linearGradient></defs>
    <path d="${g.full}" fill="none" stroke="var(--line)" stroke-width="14" stroke-linecap="round"/>
    <path data-g="part" d="${g.part}" fill="none" stroke="url(#gg)" stroke-width="14" stroke-linecap="round" opacity="${op}"/>
    <line data-g="needle" x1="100" y1="100" x2="${g.nx.toFixed(2)}" y2="${g.ny.toFixed(2)}" stroke="${color}" stroke-width="4" stroke-linecap="round" opacity="${op}"/>
    <circle cx="100" cy="100" r="7" fill="${color}"/>
    <text data-g="num" x="100" y="128" text-anchor="middle" fill="var(--text)" font-size="26" font-weight="800">${num}</text>
    <text x="100" y="144" text-anchor="middle" fill="var(--muted)" font-size="11">${esc(label)}</text>
  </svg>`;
}

function updateGauges() {
  const el = $("[data-gauge]"); if (!el) return;
  const g = gaugeGeom(S.state?.t_boiler, 0, 95);
  const op = g.finite ? "1" : "0.25";
  const part = el.querySelector('[data-g="part"]');
  if (part) { part.setAttribute("d", g.part); part.setAttribute("opacity", op); }
  const needle = el.querySelector('[data-g="needle"]');
  if (needle) {
    needle.setAttribute("x2", g.nx.toFixed(2));
    needle.setAttribute("y2", g.ny.toFixed(2));
    needle.setAttribute("opacity", op);
  }
  const num = el.querySelector('[data-g="num"]');
  if (num) num.textContent = g.finite ? fmt(g.val) : "—";
}

function bindMap() {
  const st = S.state || {}, c = S.control || {}, i = S.info || {};
  const online = S.mode === "demo" || S.wsOk || !!S.state;
  const faults = st.faults || [];
  return {
    "top.conn": { text: `${online ? t("connected") : t("disconnected")} · ${S.wsOk ? t("ws") : t("polling")}` },
    "top.dot": { cls: "dot " + (online ? "ok" : "bad") },
    "top.mode": { text: c.mode || "AUTO" },
    "top.gas": { text: st.gas ? t("on") : t("off"), color: st.gas ? COLORS.gas : "var(--dim)" },
    "top.pump": { text: st.pump ? t("on") : t("off"), color: st.pump ? COLORS.pump : "var(--dim)" },
    "ov.room": { text: fmt(st.t_room) },
    "ov.sp": { text: fmt(c.room_setpoint) },
    "ov.target": { text: fmt(st.cool_target) },
    "ov.supply": { text: fmt(st.t_supply) },
    "ov.return": { text: fmt(st.t_return) },
    "ov.out": { text: fmt(st.t_out) },
    "ov.relay": { text: `${st.gas ? "🔥" : "·"} ${st.pump ? "💧" : "·"}` },
    "ov.fsm": { text: "FSM " + (FSM[st.fsm] || st.fsm) },
    "ov.relaycard": { cls: "stat " + (st.gas ? "bad" : "ok") },
    "ov.permit": { text: `${t("permit")}: ${st.permit ? t("on") : t("off")}`, cls: "tag " + (st.permit ? "ok" : "bad") },
    "ov.emf": { text: fmt(st.emf_mv, 0) + " mV" },
    "ov.vc": { text: fmt(st.v_contact_mv) + " mV" },
    "ov.mask": { text: "0x" + (st.permit_mask || 0).toString(16) },
    "ov.uptime": { text: (i.uptime_s || 0) + "s" },
    "ct.mode": { text: c.mode || "AUTO" },
    "ct.room": { text: fmt(c.room_setpoint) },
    "ct.cool": { text: fmt(c.cool_setpoint) },
    "ct.target": { text: fmt(c.cool_target) + " °C" },
    "ct.fsm": { text: FSM[c.fsm] || String(c.fsm ?? "—") },
    "ct.override": { text: c.override_active ? `${t("on")} · ${c.override_left_s}s` : t("off") },
    "ct.maint": { text: c.maint_left_s ? c.maint_left_s + "s" : t("off") },
    "ct.mask": { text: "0x" + (c.permit_mask || 0).toString(16) },
    "ct.faultcount": { text: String(faults.length) }
  };
}

function applyBinds() {
  const m = bindMap();
  $$("[data-bind]").forEach(el => {
    const d = m[el.dataset.bind]; if (!d) return;
    if (d.text !== undefined && el.textContent !== d.text) el.textContent = d.text;
    if (d.cls !== undefined && el.className !== d.cls) el.className = d.cls;
    if (d.color !== undefined && el.style.color !== d.color) el.style.color = d.color;
  });
  const mode = S.control?.mode;
  $$("[data-modebtn]").forEach(b => {
    const on = b.dataset.modebtn === mode;
    b.classList.toggle("primary", on);
  });
  updateGauges();
}

function alertBannerHtml() {
  const bad = (S.state?.faults || []).filter(f => FAULT_INFO[f]?.sev === "bad");
  if (!bad.length) return "";
  return `<div class="banner bad"><span class="dot bad"></span><b>${t("faults")}:</b> ${bad.map(faultTag).join(" ")}</div>`;
}

function faultListHtml() {
  const f = S.state?.faults || [];
  if (!f.length) return `<div class="empty">${t("none")}</div>`;
  return `<div class="list">${f.map(code => {
    const i = FAULT_INFO[code] || {};
    return `<div class="item"><span class="dot ${i.sev || "warn"}"></span><div class="grow"><div class="title">${esc(S.lang === "ru" ? i.ru || code : i.en || code)}</div><div class="meta mono">${esc(code)}</div></div><button class="btn sm ghost" data-action="fault" data-code="${esc(code)}">${t("details")}</button></div>`;
  }).join("")}</div>`;
}

function lineChart() {
  const h = S.history.slice(-120);
  if (h.length < 2) return `<div class="empty">${t("waiting")}</div>`;
  const W = 720, H = 220, P = 34;
  const series = [["tb", COLORS.boiler, t("boiler")], ["ts", COLORS.supply, t("supply")],
                  ["tr", COLORS.return, t("return")], ["tout", COLORS.out, t("outdoor")],
                  ["room", COLORS.room, t("room")]];

  let lo = Infinity, hi = -Infinity;
  h.forEach(p => series.forEach(([k]) => {
    const v = p[k];
    if (Number.isFinite(v)) { lo = Math.min(lo, v); hi = Math.max(hi, v); }
  }));
  if (!Number.isFinite(lo)) return `<div class="empty">${t("noData")}</div>`;
  if (hi - lo < 5) { hi += 2.5; lo -= 2.5; }

  const x = i => P + i * (W - P - 10) / (h.length - 1);
  const y = v => H - 24 - (v - lo) / (hi - lo) * (H - 44);

  // Пропуски (null/NaN) рвут линию, а не рисуют её по нижней границе.
  const paths = series.map(([k, c]) => {
    let d = "", pen = false;
    h.forEach((p, i) => {
      const v = p[k];
      if (Number.isFinite(v)) {
        d += `${pen ? "L" : "M"}${x(i).toFixed(1)} ${y(v).toFixed(1)} `;
        pen = true;
      } else pen = false;
    });
    return d ? `<path d="${d.trim()}" fill="none" stroke="${c}" stroke-width="2.2" stroke-linejoin="round"/>` : "";
  }).join("");

  const grid = [0, .25, .5, .75, 1].map(f => {
    const v = lo + (hi - lo) * f, yy = y(v);
    return `<line x1="${P}" y1="${yy}" x2="${W - 10}" y2="${yy}" stroke="var(--line)" stroke-dasharray="3 5"/>` +
           `<text x="${P - 6}" y="${yy + 4}" text-anchor="end" fill="var(--dim)" font-size="10">${fmt(v, 0)}</text>`;
  }).join("");

  const labels = series.map(([k, c, name]) => {
    let last = null;
    for (let i = h.length - 1; i >= 0; i--) if (Number.isFinite(h[i][k])) { last = h[i][k]; break; }
    if (last === null) return "";
    return `<text x="${W - 8}" y="${y(last) + 4}" text-anchor="end" fill="${c}" font-size="11" font-weight="700">${name} ${fmt(last)}</text>`;
  }).join("");

  return `<svg class="chart" viewBox="0 0 ${W} ${H}" preserveAspectRatio="none">${grid}${paths}${labels}</svg>
  <div class="legend">${series.map(([k, c, name]) => `<span><i style="background:${c}"></i>${name}</span>`).join("")}</div>`;
}

function timeline() {
  const h = S.history.slice(-60);
  return `<div class="timeline">${h.map(p => `<i class="${p.gas && p.pump ? "both" : p.gas ? "gas" : p.pump ? "pump" : ""}" title="${p.gas ? "gas " : ""}${p.pump ? "pump" : ""}"></i>`).join("")}</div>
  <div class="legend"><span><i style="background:${COLORS.gas}"></i>${t("gas")}</span><span><i style="background:${COLORS.pump}"></i>${t("pump")}</span><span><i style="background:${COLORS.acid}"></i>${t("gas")}+${t("pump")}</span></div>`;
}

function faultTag(code) {
  const i = FAULT_INFO[code] || { sev: "warn", ru: code, en: code };
  return `<button class="tag ${i.sev}" data-action="fault" data-code="${esc(code)}">${esc(S.lang === "ru" ? i.ru : i.en)}</button>`;
}

function shell() {
  if (S.mode === "device" && !S.csrf) return loginView();
  return `
  ${topbar()}
  <div class="layout">
    ${nav()}
    <main class="main">${S.mode === "demo" ? `<div class="banner demo"><span class="dot info"></span><div class="grow"><b>${t("demo")}</b> · ${t("demoNote")}</div><button class="btn sm blue" data-action="connect">${t("connect")}</button></div>` : ""}
      <div id="alertBanner">${alertBannerHtml()}</div>
      ${routeView()}
    </main>
    ${quickPanel()}
  </div>
  ${S.drawer ? drawerView() : ""}
  ${S.modal ? modalView() : ""}
  <div class="toasts" id="toasts"></div>`;
}

function topbar() {
  const m = bindMap();
  return `<header class="top">
    <div class="brand">${flameSvg(30)}<div>ESP32Heat<small>${esc(S.info?.name || "Boiler control")}</small></div></div>
    <span class="pill"><span class="${m["top.dot"].cls}" data-bind="top.dot"></span><span data-bind="top.conn">${m["top.conn"].text}</span></span>
    <span class="pill">${t("mode")} <b data-bind="top.mode">${m["top.mode"].text}</b></span>
    <span class="pill">${t("gas")} <b data-bind="top.gas" style="color:${m["top.gas"].color}">${m["top.gas"].text}</b></span>
    <span class="pill">${t("pump")} <b data-bind="top.pump" style="color:${m["top.pump"].color}">${m["top.pump"].text}</b></span>
    <div class="spacer"></div>
    <button class="iconbtn ${S.sound ? "on" : ""}" data-action="sound" title="${t("sound")}">${S.sound ? "🔊" : "🔇"}</button>
    <select id="lang" data-action="lang" style="width:auto;padding:6px 8px">
      <option value="ru" ${S.lang === "ru" ? "selected" : ""}>RU</option>
      <option value="en" ${S.lang === "en" ? "selected" : ""}>EN</option>
    </select>
    ${S.mode === "device" ? `<button class="btn sm ghost" data-action="logout">${t("logout")}</button>` : ""}
  </header>`;
}

function nav() {
  const items = [["overview", "◉"], ["control", "🎚"], ["profiles", "🗂"], ["config", "⚙"], ["net", "📶"], ["ota", "⬆"], ["system", "🖥"]];
  const bad = (S.state?.faults || []).length;
  return `<nav class="nav">${items.map(([r, ic]) => `<a href="#${r}" class="${S.route === r ? "active" : ""}" data-route="${r}"><span>${ic}</span><span>${t(r)}</span>${r === "overview" && bad ? `<span class="badge">${bad}</span>` : ""}</a>`).join("")}</nav>`;
}

function quickPanel() {
  const c = S.control || {}; const cfg = S.configDraft || S.config || {};
  const val = q => q.kind === "control" ? (S.quick[q.key] ?? c[q.key]) : (S.quick[q.key] ?? cfg[q.key]);
  return `<aside class="quick">
    <section class="card"><header><h2>${t("quick")}</h2><span class="tag ok">${t("live")}</span></header><div class="body">
      ${QUICK.map(q => {
        const v = val(q) ?? q.min ?? 0; const id = "q_" + q.key.replace(/\./g, "_");
        if (q.type === "select") return `<div class="field"><label for="${id}">${t(q.label)}</label><select id="${id}" data-quick="${q.key}" data-kind="${q.kind}" data-keep="1">${q.options.map(o => `<option ${o === v ? "selected" : ""}>${o}</option>`).join("")}</select></div>`;
        if (q.type === "range") return `<div class="field"><label for="${id}">${t(q.label)} <output id="${id}_o">${fmt(v, q.step < 1 ? 2 : 0)} ${q.unit || ""}</output></label><input id="${id}" type="range" min="${q.min}" max="${q.max}" step="${q.step}" value="${v}" data-quick="${q.key}" data-kind="${q.kind}" data-keep="1"></div>`;
        return `<div class="field"><label for="${id}">${t(q.label)}${q.unit ? `, ${q.unit}` : ""}</label><input id="${id}" type="number" min="${q.min}" max="${q.max}" step="${q.step}" value="${v}" data-quick="${q.key}" data-kind="${q.kind}" data-keep="1"></div>`;
      }).join("")}
      <div class="row">
        <button class="btn danger" data-action="stop">⛔ ${t("stop")}</button>
        <button class="btn" data-action="ack">✓ ${t("ack")}</button>
        <button class="btn ghost" data-action="clearOverride">${t("clear")}</button>
      </div>
    </div></section>
    ${S.mode === "demo" ? `<section class="card"><header><h2>${t("scenarios")}</h2></header><div class="body chips">
      <button class="chip" data-action="scenario" data-s="cold">${t("cold")}</button>
      <button class="chip" data-action="scenario" data-s="sensor">${t("sensorFail")}</button>
      <button class="chip" data-action="scenario" data-s="mains">${t("mainsFail")}</button>
      <button class="chip" data-action="scenario" data-s="overheat">${t("overheat")}</button>
      <button class="chip" data-action="scenario" data-s="welded">${t("welded")}</button>
    </div></section>` : ""}
  </aside>`;
}

function routeView() {
  switch (S.route) {
    case "overview": return overview();
    case "control": return controlView();
    case "profiles": return profilesView();
    case "config": return configView();
    case "net": return netView();
    case "ota": return otaView();
    case "system": return systemView();
    default: return overview();
  }
}

function overview() {
  const m = bindMap();
  return `
  <div class="hero">
    <section class="card"><header><h2>${t("room")}</h2><span class="${m["ov.permit"].cls}" data-bind="ov.permit">${m["ov.permit"].text}</span></header><div class="body">
      <div class="between"><div><div class="big" style="color:${COLORS.room}"><span data-bind="ov.room">${m["ov.room"].text}</span><span class="u"> °C</span></div><div class="sub">${t("setpoint")}: <b data-bind="ov.sp">${m["ov.sp"].text}</b> · ${t("target")}: <b data-bind="ov.target">${m["ov.target"].text}</b> °C</div></div>
      ${gauge(S.state?.t_boiler, 0, 95, t("boiler"), COLORS.boiler)}</div>
      <div class="grid g4" style="margin-top:14px">
        <div class="stat heat"><span class="k">${t("supply")}</span><span class="v" data-bind="ov.supply">${m["ov.supply"].text}</span><span class="u">°C</span></div>
        <div class="stat pump"><span class="k">${t("return")}</span><span class="v" data-bind="ov.return">${m["ov.return"].text}</span><span class="u">°C</span></div>
        <div class="stat"><span class="k">${t("outdoor")}</span><span class="v" style="color:${COLORS.out}" data-bind="ov.out">${m["ov.out"].text}</span><span class="u">°C</span></div>
        <div class="${m["ov.relaycard"].cls}" data-bind="ov.relaycard"><span class="k">${t("gas")} / ${t("pump")}</span><span class="v" data-bind="ov.relay">${m["ov.relay"].text}</span><span class="u" data-bind="ov.fsm">${m["ov.fsm"].text}</span></div>
      </div>
    </div></section>
    <section class="card"><header><h2>${t("faults")}</h2><button class="btn sm" data-action="ack">${t("ack")}</button></header><div class="body">
      <div id="faultList">${faultListHtml()}</div>
      <div class="kv" style="margin-top:14px"><dt>EMF</dt><dd data-bind="ov.emf">${m["ov.emf"].text}</dd><dt>V contact</dt><dd data-bind="ov.vc">${m["ov.vc"].text}</dd><dt>permit_mask</dt><dd data-bind="ov.mask">${m["ov.mask"].text}</dd><dt>${t("uptime")}</dt><dd data-bind="ov.uptime">${m["ov.uptime"].text}</dd></div>
    </div></section>
  </div>
  <section class="card"><header><h2>${t("chart")}</h2></header><div class="body" id="chart">${lineChart()}</div></section>
  <section class="card"><header><h2>${t("timeline")}</h2></header><div class="body" id="timeline">${timeline()}</div></section>`;
}

function controlView() {
  const m = bindMap();
  return `<section class="card"><header><h2>${t("control")}</h2><span class="tag info">${t("live")}</span></header><div class="body">
    <div class="grid g3">
      <div class="stat"><span class="k">${t("mode")}</span><span class="v" style="font-size:22px" data-bind="ct.mode">${m["ct.mode"].text}</span></div>
      <div class="stat heat"><span class="k">${t("setpoint")}</span><span class="v" data-bind="ct.room">${m["ct.room"].text}</span><span class="u">°C</span></div>
      <div class="stat pump"><span class="k">${t("coolSet")}</span><span class="v" data-bind="ct.cool">${m["ct.cool"].text}</span><span class="u">°C</span></div>
    </div>
    <div class="kv" style="margin-top:16px">
      <dt>${t("target")}</dt><dd data-bind="ct.target">${m["ct.target"].text}</dd><dt>FSM</dt><dd data-bind="ct.fsm">${m["ct.fsm"].text}</dd>
      <dt>override</dt><dd data-bind="ct.override">${m["ct.override"].text}</dd>
      <dt>MAINT</dt><dd data-bind="ct.maint">${m["ct.maint"].text}</dd>
      <dt>permit_mask</dt><dd data-bind="ct.mask">${m["ct.mask"].text}</dd>
    </div>
    <div class="row" style="margin-top:16px">
      <button class="btn danger" data-action="stop">⛔ ${t("stop")}</button>
      <button class="btn" data-action="ack">✓ ${t("ack")}</button>
      <button class="btn ghost" data-action="clearOverride">${t("clear")}</button>
      ${MODES.map(x => `<button class="btn sm ${S.control?.mode === x ? "primary" : ""}" data-action="mode" data-mode="${x}" data-modebtn="${x}">${x}</button>`).join("")}
    </div>
  </div></section>`;
}

function filteredProfiles() {
  let p = [...S.profiles];
  const q = S.profileQuery.trim().toLowerCase();
  if (q) p = p.filter(x => (x.name + x.note + (x.tags || []).join(" ")).toLowerCase().includes(q));
  if (S.profileFilter !== "all") p = p.filter(x => (x.tags || []).includes(S.profileFilter));
  const dir = S.profileSort.endsWith("-desc") ? -1 : 1;
  const key = S.profileSort.replace(/-desc$/, "");
  p.sort((a, b) => key === "name" ? dir * a.name.localeCompare(b.name) : key === "room" ? dir * (a.room - b.room) : dir * ((a.order ?? 0) - (b.order ?? 0)));
  return p;
}
function profilesView() {
  const p = filteredProfiles(); const tags = [...new Set(S.profiles.flatMap(x => x.tags || []))];
  return `<section class="card"><header><h2>${t("profiles")}</h2><button class="btn sm primary" data-action="profileNew">+ ${t("create")}</button></header><div class="body">
    <div class="row" style="margin-bottom:12px">
      <input id="pq" data-keep="1" placeholder="${t("search")}" value="${esc(S.profileQuery)}" data-action="pq" style="max-width:240px">
      <select data-action="psort" style="max-width:180px"><option value="order" ${S.profileSort === "order" ? "selected" : ""}>${t("drag")}</option><option value="name" ${S.profileSort === "name" ? "selected" : ""}>${t("name")} ↑</option><option value="name-desc" ${S.profileSort === "name-desc" ? "selected" : ""}>${t("name")} ↓</option><option value="room" ${S.profileSort === "room" ? "selected" : ""}>${t("room")} ↑</option><option value="room-desc" ${S.profileSort === "room-desc" ? "selected" : ""}>${t("room")} ↓</option></select>
      <div class="chips"><button class="chip ${S.profileFilter === "all" ? "active" : ""}" data-action="pfilter" data-f="all">${t("all")}</button>${tags.map(x => `<button class="chip ${S.profileFilter === x ? "active" : ""}" data-action="pfilter" data-f="${esc(x)}">${esc(x)}</button>`).join("")}</div>
      <div class="spacer"></div>
      ${S.selected.size ? `<span class="tag warn">${t("bulk")}: ${S.selected.size}</span><button class="btn sm danger" data-action="bulkDelete">${t("deleteSel")}</button><button class="btn sm ghost" data-action="clearSel">${t("clearSel")}</button>` : `<button class="btn sm ghost" data-action="selectAll">${t("selectAll")}</button>`}
    </div>
    <div class="list" id="plist">${p.map(x => `<div class="item" draggable="true" data-id="${x.id}">
      <span class="grip">⠿</span><input type="checkbox" data-action="psel" data-id="${x.id}" ${S.selected.has(x.id) ? "checked" : ""}>
      <div class="grow"><div class="title">${esc(x.name)}</div><div class="meta">${esc(x.note || "")} · ${x.mode} · ${x.room}°C / ${x.cool}°C · TTL ${x.ttl}s</div></div>
      <button class="btn sm primary" data-action="papply" data-id="${x.id}">${t("apply")}</button>
      <button class="btn sm ghost" data-action="pedit" data-id="${x.id}">${t("edit")}</button>
      <button class="btn sm ghost" data-action="pdup" data-id="${x.id}">${t("duplicate")}</button>
      <button class="btn sm ghost" data-action="pdel" data-id="${x.id}">${t("del")}</button>
    </div>`).join("") || `<div class="empty">${t("noData")}</div>`}</div>
  </div></section>`;
}

function configGroups() { const g = [...new Set(Object.keys(S.configDraft || {}).map(k => k.split(".")[0]))]; return g; }
function configView() {
  const d = S.configDraft || {}; let keys = Object.keys(d).filter(k => k !== "cfg.version");
  const q = S.configQuery.trim().toLowerCase(); if (q) keys = keys.filter(k => k.toLowerCase().includes(q));
  if (S.configGroup !== "all") keys = keys.filter(k => k.startsWith(S.configGroup + "."));
  keys.sort((a, b) => S.configSort === "group" ? a.localeCompare(b) : S.configSort === "value" ? String(d[a]).localeCompare(String(d[b])) : a.localeCompare(b));
  const dirty = JSON.stringify(d) !== JSON.stringify(S.config);
  return `<section class="card"><header><h2>${t("config")}</h2>${dirty ? `<span class="tag warn">●</span>` : ""}
    <div class="spacer"></div><button class="btn sm" data-action="cfgExport">${t("export")}</button><button class="btn sm" data-action="cfgImport">${t("import")}</button><button class="btn sm danger" data-action="cfgReset">${t("reset")}</button><button class="btn sm primary" data-action="cfgSave" ${dirty ? "" : "disabled"}>${t("save")}</button></header><div class="body">
    <div class="row" style="margin-bottom:12px"><input data-keep="1" placeholder="${t("search")}" value="${esc(S.configQuery)}" data-action="cq" style="max-width:240px">
    <select data-action="cgroup" style="max-width:160px"><option value="all">${t("all")}</option>${configGroups().map(g => `<option ${S.configGroup === g ? "selected" : ""}>${g}</option>`).join("")}</select>
    <select data-action="csort" style="max-width:160px"><option value="key" ${S.configSort === "key" ? "selected" : ""}>key</option><option value="group" ${S.configSort === "group" ? "selected" : ""}>group</option><option value="value" ${S.configSort === "value" ? "selected" : ""}>value</option></select></div>
    <div style="max-height:58vh;overflow:auto"><table class="table"><thead><tr><th>key</th><th>value</th><th>type</th></tr></thead><tbody>
    ${keys.map(k => { const v = d[k]; const type = typeof v; const id = "c_" + k.replace(/\./g, "_");
      let inp; if (type === "boolean") inp = `<input id="${id}" type="checkbox" data-cfg="${k}" ${v ? "checked" : ""} data-keep="1">`;
      else if (type === "number") inp = `<input id="${id}" type="number" step="any" data-cfg="${k}" value="${v}" data-keep="1">`;
      else inp = `<input id="${id}" type="text" data-cfg="${k}" value="${esc(v)}" data-keep="1">`;
      return `<tr><td class="mono">${esc(k)}</td><td>${inp}</td><td><span class="tag">${type}</span></td></tr>`; }).join("")}
    </tbody></table></div>
  </div></section>`;
}

function signal(rssi) { const lvl = rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : 1; return `<span class="signal">${[1, 2, 3, 4].map(i => `<i class="${i <= lvl ? "on" : ""}" style="height:${i * 3 + 2}px"></i>`).join("")}</span>`; }
function netView() {
  const n = S.net || {}; const w = S.wifi || {}; const sc = S.scan || { results: [] };
  return `<div class="grid g2">
    <section class="card"><header><h2>${t("net")}</h2></header><div class="body"><div class="kv">
      <dt>STA</dt><dd>${esc(n.sta)}</dd><dt>${t("ip")}</dt><dd>${esc(n.ip || "—")}</dd><dt>${t("rssi")}</dt><dd>${n.rssi ?? "—"} dBm</dd>
      <dt>${t("ap")}</dt><dd>${n.ap ? esc(n.ap_ssid) : t("off")}</dd><dt>${t("clients")}</dt><dd>${n.ap_clients ?? 0}</dd><dt>${t("mdns")}</dt><dd>${esc(n.mdns)}</dd></div></div></section>
    <section class="card"><header><h2>Wi-Fi</h2><button class="btn sm blue" data-action="scan" ${sc.busy ? "disabled" : ""}>${sc.busy ? t("scanning") : t("scan")}</button></header><div class="body">
      <div class="field"><label>${t("ssid")}</label><input id="w_ssid" data-keep="1" value="${esc(w.ssid || "")}"></div>
      <div class="field"><label>${t("pass")}</label><input id="w_pass" type="password" data-keep="1" value="${esc(w.pass || "")}"></div>
      <div class="switch"><span>${t("dhcp")}</span><input id="w_dhcp" type="checkbox" ${w.dhcp ? "checked" : ""}></div>
      <div class="grid g3"><div class="field"><label>${t("ip")}</label><input id="w_ip" data-keep="1" value="${esc(w.ip || "")}"></div><div class="field"><label>${t("mask")}</label><input id="w_mask" data-keep="1" value="${esc(w.mask || "")}"></div><div class="field"><label>${t("gw")}</label><input id="w_gw" data-keep="1" value="${esc(w.gw || "")}"></div></div>
      <div class="field"><label>${t("host")}</label><input id="w_host" data-keep="1" value="${esc(w.hostname || "")}"></div>
      <button class="btn primary" data-action="wifiSave">${t("saveWifi")}</button>
      <div class="list" style="margin-top:14px">${(sc.results || []).map(r => `<div class="item"><div class="grow"><div class="title">${esc(r.ssid)}</div><div class="meta">${r.rssi} dBm · ${r.secure ? "🔒" : "🔓"}</div></div>${signal(r.rssi)}<button class="btn sm ghost" data-action="pickSsid" data-ssid="${esc(r.ssid)}">${t("apply")}</button></div>`).join("") || `<div class="empty">${t("noData")}</div>`}</div>
    </div></section>
  </div>`;
}

function otaView() {
  const o = S.ota || {}; const maint = S.control?.mode === "MAINT";
  const can = maint && o.pubkeys > 0 && !S.uploading;
  return `<section class="card"><header><h2>${t("ota")}</h2><span class="tag ${o.pubkeys ? "ok" : "bad"}">${t("keys")}: ${o.pubkeys}</span></header><div class="body">
    ${!maint ? `<div class="banner"><span class="dot warn"></span>${t("maintNeed")}</div>` : ""}
    <div class="grid g4" style="margin:14px 0">
      <div class="stat"><span class="k">${t("phase")}</span><span class="v" style="font-size:20px">${["IDLE", "RECEIVING", "VERIFYING", "ACTIVATED", "FAILED"][o.phase] || o.phase}</span></div>
      <div class="stat"><span class="k">${t("maxImage")}</span><span class="v" style="font-size:20px">${((o.max_image_size || 0) / 1048576).toFixed(1)}<span class="u"> MB</span></span></div>
      <div class="stat ${o.pending ? "warn" : "ok"}"><span class="k">${t("pending")}</span><span class="v" style="font-size:20px">${o.pending ? t("on") : t("off")}</span></div>
      <div class="stat"><span class="k">${t("attempts")}</span><span class="v" style="font-size:20px">${o.attempts}/${o.max_attempts}</span></div>
    </div>
    <div class="field"><label>${t("firmware")}</label><input id="ota_bin" type="file" accept=".bin,application/octet-stream"></div>
    <div class="field"><label>${t("signature")}</label><input id="ota_sig" type="file" accept=".sig,application/octet-stream"></div>
    <div class="progress"><i style="width:${S.otaProgress}%"></i></div>
    <div class="row" style="margin-top:12px"><button class="btn primary" data-action="otaUpload" ${can && S.otaFile && S.otaSig ? "" : "disabled"}>⬆ ${t("upload")}</button><span class="sub">${S.otaFile ? esc(S.otaFile.name) + " · " + S.otaFile.size + " B" : t("noData")}</span></div>
    ${o.error ? `<div class="banner bad" style="margin-top:12px">${esc(o.error)}</div>` : ""}
  </div></section>`;
}

function systemView() {
  const i = S.info || {}; const h = S.health || {}; const m = S.metrics || {};
  return `<div class="grid g2">
    <section class="card"><header><h2>${t("system")}</h2></header><div class="body"><div class="kv">
      <dt>${t("version")}</dt><dd>${esc(i.fw_version)}</dd><dt>${t("chip")}</dt><dd>${esc(i.chip)} · ${i.cores}×${i.freq_mhz} MHz</dd>
      <dt>${t("flash")}</dt><dd>${i.flash_mb} MB</dd><dt>${t("psram")}</dt><dd>${i.psram_mb} MB</dd>
      <dt>${t("uptime")}</dt><dd>${i.uptime_s}s</dd><dt>reset</dt><dd>${i.reset_reason}</dd><dt>build</dt><dd>${esc(i.build_date)}</dd></div></div></section>
    <section class="card"><header><h2>${t("health")}</h2><span class="tag ${h.ok ? "ok" : "bad"}">${h.ok ? "OK" : t("faults")}</span></header><div class="body"><div class="kv">
      <dt>${t("heap")}</dt><dd>${h.heap_free} / min ${h.heap_min}</dd><dt>PSRAM</dt><dd>${m.psram_free}</dd>
      <dt>${t("sd")}</dt><dd>${esc(h.sd)}</dd><dt>${t("sessions")}</dt><dd>${m.sessions}</dd>
      <dt>${t("rssi")}</dt><dd>${m.wifi_rssi}</dd><dt>${t("reconnects")}</dt><dd>${m.wifi_reconnects}</dd><dt>${t("errors")}</dt><dd>${m.sd_errors}</dd></div></div></section>
    <section class="card"><header><h2>${t("cycles")}</h2></header><div class="body"><div class="grid g2">
      <div class="stat heat"><span class="k">${t("gas")}</span><span class="v">${m.relay_gas_cycles}</span><span class="u">${fmt(m.relay_gas_hours)} ${t("hours")}</span></div>
      <div class="stat pump"><span class="k">${t("pump")}</span><span class="v">${m.relay_pump_cycles}</span><span class="u">${fmt(m.relay_pump_hours)} ${t("hours")}</span></div>
    </div></div></section>
    <section class="card"><header><h2>${t("sound")} / ${t("lang")}</h2></header><div class="body">
      <div class="switch"><span>${t("sound")}</span><input type="checkbox" data-action="soundToggle" ${S.sound ? "checked" : ""}></div>
      <div class="field"><label>${t("lang")}</label><select data-action="lang"><option value="ru" ${S.lang === "ru" ? "selected" : ""}>Русский</option><option value="en" ${S.lang === "en" ? "selected" : ""}>English</option></select></div>
      ${S.mode === "device" ? `<button class="btn danger" data-action="logout">${t("logout")}</button>` : ""}
    </div></section>
  </div>`;
}

function loginView() {
  return `<div class="login"><div class="box fade">
    <div class="flame">${flameSvg(64)}</div>
    <h1>ESP32Heat</h1><div class="sub">${S.mustChange ? t("changePass") : t("deviceLogin")}</div>
    ${S.mustChange ? `
      <div class="field" style="margin-top:16px"><label>${t("oldPass")}</label><input id="lp_old" type="password"></div>
      <div class="field"><label>${t("newPass")}</label><input id="lp_new" type="password" minlength="8"></div>
      <button class="btn primary" data-action="changePass" style="width:100%">${t("save")}</button>
    ` : `
      <div class="field" style="margin-top:16px"><label>${t("user")}</label><input id="lp_user" value="admin" data-keep="1"></div>
      <div class="field"><label>${t("pass")}</label><input id="lp_pass" type="password" data-keep="1"></div>
      <button class="btn primary" data-action="login" style="width:100%">${t("enter")}</button>
    `}
    <div class="row" style="margin-top:14px"><button class="btn ghost sm" data-action="demo">${t("demoLogin")}</button></div>
    <div id="loginErr" class="sub" style="color:var(--danger);margin-top:10px"></div>
  </div></div><div class="toasts" id="toasts"></div>`;
}

function drawerView() {
  const d = S.drawer;
  if (d.type === "fault") {
    const i = FAULT_INFO[d.code] || { ru: d.code, en: d.code, hint: "" };
    return `<div class="scrim" data-action="closeDrawer"></div><aside class="drawer"><header><span class="dot ${i.sev || "warn"}"></span><b>${esc(S.lang === "ru" ? i.ru : i.en)}</b><div class="spacer"></div><button class="iconbtn" data-action="closeDrawer">✕</button></header><div class="body">
      <div class="mono tag">${esc(d.code)}</div><p>${esc(i.hint || "")}</p>
      <div class="row"><button class="btn" data-action="ack">${t("ack")}</button><button class="btn ghost" data-action="closeDrawer">${t("close")}</button></div>
    </div></aside>`;
  }
  if (d.type === "profile") {
    const p = d.profile;
    return `<div class="scrim" data-action="closeDrawer"></div><aside class="drawer"><header><b>${p.id ? t("edit") : t("create")}</b><div class="spacer"></div><button class="iconbtn" data-action="closeDrawer">✕</button></header><div class="body">
      <div class="field"><label>${t("name")}</label><input id="pf_name" data-keep="1" value="${esc(p.name || "")}"></div>
      <div class="field"><label>Note</label><input id="pf_note" data-keep="1" value="${esc(p.note || "")}"></div>
      <div class="field"><label>${t("mode")}</label><select id="pf_mode">${["AUTO", "MANUAL", "OFF", "SUMMER"].map(m => `<option ${p.mode === m ? "selected" : ""}>${m}</option>`).join("")}</select></div>
      <div class="grid g2"><div class="field"><label>${t("room")} °C</label><input id="pf_room" type="number" min="5" max="30" step=".5" value="${p.room ?? 22}"></div><div class="field"><label>${t("coolSet")} °C</label><input id="pf_cool" type="number" min="33" max="85" value="${p.cool ?? 55}"></div></div>
      <div class="grid g2"><div class="field"><label>${t("ttl")}</label><input id="pf_ttl" type="number" min="0" max="86400" step="60" value="${p.ttl ?? 0}"></div><div class="field"><label>${t("hyst")}</label><input id="pf_hyst" type="number" min="2" max="15" step=".5" value="${p.hyst ?? 5}"></div></div>
      <div class="grid g2"><div class="field"><label>${t("minOn")}</label><input id="pf_minOn" type="number" min="60" max="1200" step="30" value="${p.minOn ?? 300}"></div><div class="field"><label>${t("minOff")}</label><input id="pf_minOff" type="number" min="60" max="1800" step="30" value="${p.minOff ?? 300}"></div></div>
      <div class="field"><label>${t("lag")}</label><input id="pf_lag" type="number" min="0" max="1800" step="30" value="${p.lag ?? 300}"></div>
      <div class="field"><label>tags (comma)</label><input id="pf_tags" data-keep="1" value="${esc((p.tags || []).join(", "))}"></div>
      <div class="row"><button class="btn primary" data-action="profileSave">${t("save")}</button><button class="btn ghost" data-action="closeDrawer">${t("cancel")}</button></div>
    </div></aside>`;
  }
  return "";
}

function modalView() {
  const m = S.modal;
  if (m.type === "reset") return `<div class="modal"><div class="scrim" data-action="closeModal"></div><div class="box"><h3>${t("reset")}</h3><p class="sub">${t("confirmReset")}</p><input id="resetConfirm" data-keep="1" placeholder="СБРОС / RESET"><div class="row" style="margin-top:14px"><button class="btn danger" data-action="resetConfirm">${t("reset")}</button><button class="btn ghost" data-action="closeModal">${t("cancel")}</button></div></div></div>`;
  if (m.type === "import") return `<div class="modal"><div class="scrim" data-action="closeModal"></div><div class="box"><h3>${t("import")}</h3><input id="importFile" type="file" accept=".json,application/json"><div class="row" style="margin-top:14px"><button class="btn primary" data-action="importConfirm">${t("import")}</button><button class="btn ghost" data-action="closeModal">${t("cancel")}</button></div></div></div>`;
  return "";
}

function renderToasts() {
  const el = $("#toasts"); if (!el) return;
  el.innerHTML = S.toasts.map(x => `<div class="toast ${x.kind}"><div class="grow">${esc(x.msg)}</div>${x.undo ? `<button class="btn sm" data-action="undo" data-id="${x.id}">${t("undo")}</button>` : ""}<button class="iconbtn" data-action="dismiss" data-id="${x.id}">✕</button></div>`).join("");
}

let renderQueued = false;

function render() {
  if (S.interacting) { renderQueued = true; return; }
  const app = $("#app"); const active = document.activeElement;
  const keep = active && active.dataset && active.dataset.keep ? { id: active.id, s: active.selectionStart, e: active.selectionEnd } : null;
  app.innerHTML = shell();
  const main = $(".main");
  if (main && S._lastRoute !== S.route) { main.classList.add("fade"); S._lastRoute = S.route; }
  S._faultKey = (S.state?.faults || []).join(",");
  applyBinds();
  renderToasts();
  if (keep && keep.id) { const el = document.getElementById(keep.id); if (el) { el.focus(); try { el.setSelectionRange(keep.s, keep.e); } catch {} } }
  renderQueued = false;
}

function renderTop() { applyBinds(); }

function renderDynamic() {
  if (S.interacting) return;
  applyBinds();
  const key = (S.state?.faults || []).join(",");
  if (key !== S._faultKey) {
    S._faultKey = key;
    const ab = $("#alertBanner"); if (ab) ab.innerHTML = alertBannerHtml();
    const fl = $("#faultList"); if (fl) fl.innerHTML = faultListHtml();
    const nv = $(".nav"); if (nv) nv.outerHTML = nav();
  }
  const ch = $("#chart"); if (ch) ch.innerHTML = lineChart();
  const tl = $("#timeline"); if (tl) tl.innerHTML = timeline();
}

const debounce = (fn, ms) => { let h; return (...a) => { clearTimeout(h); h = setTimeout(() => fn(...a), ms); }; };
const pushControl = debounce(async () => {
  const q = S.quick; const body = {};
  if (q.room_setpoint != null) body.room_setpoint = +q.room_setpoint;
  if (q.cool_setpoint != null) body.cool_setpoint = +q.cool_setpoint;
  if (q.mode) body.mode = q.mode;
  if (q.ttl_s != null) body.ttl_s = +q.ttl_s;
  if (S.mode === "demo") { const d = S.demo; d.roomSp = +q.room_setpoint; d.coolSp = +q.cool_setpoint; d.mode = q.mode; d.ttl = +q.ttl_s || 0; toast(t("sent"), "ok"); return; }
  try { await api("/control", { method: "PUT", body }); S.control = await api("/control"); toast(t("sent"), "ok"); render(); } catch (e) { toast(e.message, "bad"); }
}, 350);
const pushConfig = debounce(async () => {
  const body = {}; QUICK.filter(q => q.kind === "config").forEach(q => { if (S.quick[q.key] != null) body[q.key] = +S.quick[q.key]; });
  if (S.mode === "demo") { Object.assign(S.demo.cfg, body); Object.assign(S.configDraft, body); Object.assign(S.config, body); toast(t("saved"), "ok"); return; }
  try { await api("/config", { method: "PUT", body }); S.config = await api("/config"); S.configDraft = { ...S.config }; toast(t("saved"), "ok"); render(); } catch (e) { toast(e.message, "bad"); }
}, 450);

async function applyProfile(p) {
  const prev = { ...S.quick };
  S.quick = { ...S.quick, room_setpoint: p.room, cool_setpoint: p.cool, mode: p.mode, ttl_s: p.ttl, "cool.hyst": p.hyst, "relay.min_on": p.minOn, "relay.min_off": p.minOff, "pump.lag": p.lag };
  render();
  if (S.mode === "demo") { const d = S.demo; d.roomSp = p.room; d.coolSp = p.cool; d.mode = p.mode; d.ttl = p.ttl; Object.assign(d.cfg, { "cool.hyst": p.hyst, "relay.min_on": p.minOn, "relay.min_off": p.minOff, "pump.lag": p.lag }); toast(t("profileApplied"), "ok", () => { S.quick = prev; applyProfile({ ...p, room: prev.room_setpoint, cool: prev.cool_setpoint, mode: prev.mode, ttl: prev.ttl_s, hyst: prev["cool.hyst"], minOn: prev["relay.min_on"], minOff: prev["relay.min_off"], lag: prev["pump.lag"] }); }); return; }
  try {
    await api("/control", { method: "PUT", body: { mode: p.mode, room_setpoint: p.room, cool_setpoint: p.cool, ttl_s: p.ttl } });
    await api("/config", { method: "PUT", body: { "cool.hyst": p.hyst, "relay.min_on": p.minOn, "relay.min_off": p.minOff, "pump.lag": p.lag } });
    S.control = await api("/control"); S.config = await api("/config"); S.configDraft = { ...S.config };
    toast(t("profileApplied"), "ok"); render();
  } catch (e) { S.quick = prev; toast(e.message, "bad"); render(); }
}

function b64(buf) { const u = new Uint8Array(buf); let s = ""; for (let i = 0; i < u.length; i += 0x8000) s += String.fromCharCode.apply(null, u.subarray(i, i + 0x8000)); return btoa(s); }
function uploadOta() {
  if (!S.otaFile || !S.otaSig) return;
  S.uploading = true; S.otaProgress = 0; render();
  S.otaSig.arrayBuffer().then(sig => {
    const xhr = new XMLHttpRequest();
    xhr.open("POST", "/api/v1/ota/upload");
    xhr.setRequestHeader("X-CSRF-Token", S.csrf || "");
    xhr.setRequestHeader("X-OTA-Sig", b64(sig));
    xhr.setRequestHeader("Content-Type", "application/octet-stream");
    xhr.upload.onprogress = e => { if (e.lengthComputable) { S.otaProgress = Math.round(e.loaded / e.total * 100); const p = $(".progress i"); if (p) p.style.width = S.otaProgress + "%"; } };
    xhr.onload = () => { S.uploading = false; if (xhr.status === 200) { toast(t("sent"), "ok"); S.otaProgress = 100; } else { let m = xhr.responseText; try { m = JSON.parse(m).code; } catch {} toast(m || t("error"), "bad"); } render(); };
    xhr.onerror = () => { S.uploading = false; toast(t("error"), "bad"); render(); };
    xhr.send(S.otaFile);
  });
}

function download(name, text, type = "application/json") {
  const a = document.createElement("a"); a.href = URL.createObjectURL(new Blob([text], { type })); a.download = name; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 1000);
}

document.addEventListener("click", async e => {
  const el = e.target.closest("[data-action],[data-route]"); if (!el) return;
  if (el.dataset.route) { S.route = el.dataset.route; location.hash = S.route; render(); click(); return; }
  const a = el.dataset.action; click();
  try {
    switch (a) {
      case "sound": S.sound = !S.sound; localStorage.setItem("heat.sound", S.sound ? "1" : "0"); render(); break;
      case "soundToggle": S.sound = el.checked; localStorage.setItem("heat.sound", S.sound ? "1" : "0"); render(); break;
      case "connect": location.reload(); break;
      case "demo": S.mode = "demo"; initDemo(); render(); break;
      case "logout": if (S.mode === "device") { try { await api("/auth/logout", { method: "POST" }); } catch {} S.csrf = null; } render(); break;
      case "login": {
        const u = $("#lp_user").value, p = $("#lp_pass").value;
        try { const r = await api("/auth/login", { method: "POST", body: { user: u, pass: p } }); S.csrf = r.csrf; S.mustChange = r.must_change_password; if (!S.mustChange) { await loadDevice(); connectWS(); } render(); } catch (err) { const le = $("#loginErr"); if (le) le.textContent = err.message; }
        break;
      }
      case "changePass": {
        try { await api("/auth/password", { method: "POST", body: { old: $("#lp_old").value, new: $("#lp_new").value } }); S.mustChange = false; S.csrf = null; toast(t("passChanged"), "ok"); render(); } catch (err) { toast(err.message, "bad"); }
        break;
      }
      case "stop": {
        if (S.mode === "demo") { S.demo.mode = "OFF"; S.demo.gas = false; toast(t("sent"), "warn", () => { S.demo.mode = "AUTO"; }); render(); }
        else { await api("/control/stop", { method: "POST" }); toast(t("sent"), "warn", async () => { await api("/control/override/clear", { method: "POST" }); render(); }); S.control = await api("/control"); render(); }
        break;
      }
      case "ack": {
        if (S.mode === "demo") { S.demo.faults.clear(); S.demo.tw = Math.min(S.demo.tw, 70); toast(t("sent"), "ok"); render(); }
        else { const r = await api("/control/ack", { method: "POST" }); toast(`${t("ack")}: ${(r.cleared || []).join(", ") || t("none")}`, "ok"); S.control = await api("/control"); render(); }
        break;
      }
      case "clearOverride": {
        if (S.mode === "demo") { S.demo.mode = "AUTO"; S.demo.ttl = 0; toast(t("sent"), "ok"); render(); }
        else { await api("/control/override/clear", { method: "POST" }); S.control = await api("/control"); toast(t("sent"), "ok"); render(); }
        break;
      }
      case "mode": {
        const m = el.dataset.mode; S.quick.mode = m;
        if (S.mode === "demo") { S.demo.mode = m; render(); } else { await api("/control", { method: "PUT", body: { mode: m } }); S.control = await api("/control"); render(); }
        break;
      }
      case "fault": S.drawer = { type: "fault", code: el.dataset.code }; render(); break;
      case "closeDrawer": S.drawer = null; render(); break;
      case "closeModal": S.modal = null; render(); break;
      case "scenario": {
        const d = S.demo; const s = el.dataset.s;
        if (s === "cold") { d.tw = 20; d.room = 16; d.faults.clear(); d.boilerOk = true; d.mains = true; d.welded = false; }
        if (s === "sensor") d.boilerOk = !d.boilerOk;
        if (s === "mains") d.mains = !d.mains;
        if (s === "overheat") d.tw = 90;
        if (s === "welded") d.welded = !d.welded;
        render(); break;
      }
      case "profileNew": S.drawer = { type: "profile", profile: { name: "", note: "", mode: "AUTO", room: 22, cool: 55, ttl: 0, hyst: 5, minOn: 300, minOff: 300, lag: 300, tags: [] } }; render(); break;
      case "pedit": S.drawer = { type: "profile", profile: { ...S.profiles.find(p => p.id === el.dataset.id) } }; render(); break;
      case "pdup": { const p = S.profiles.find(x => x.id === el.dataset.id); const n = { ...p, id: "p" + now(), name: p.name + " copy", order: S.profiles.length }; S.profiles.push(n); saveProfiles(); render(); break; }
      case "pdel": { const id = el.dataset.id; const idx = S.profiles.findIndex(p => p.id === id); const [rm] = S.profiles.splice(idx, 1); saveProfiles(); render(); toast(t("deleted") + ": " + rm.name, "warn", () => { S.profiles.splice(idx, 0, rm); saveProfiles(); render(); }); break; }
      case "bulkDelete": { const ids = [...S.selected]; const rm = S.profiles.filter(p => ids.includes(p.id)); S.profiles = S.profiles.filter(p => !ids.includes(p.id)); S.selected.clear(); saveProfiles(); render(); toast(t("deleted") + ": " + rm.length, "warn", () => { S.profiles.push(...rm); saveProfiles(); render(); }); break; }
      case "papply": applyProfile(S.profiles.find(p => p.id === el.dataset.id)); break;
      case "psel": { const id = el.dataset.id; el.checked ? S.selected.add(id) : S.selected.delete(id); render(); break; }
      case "selectAll": filteredProfiles().forEach(p => S.selected.add(p.id)); render(); break;
      case "clearSel": S.selected.clear(); render(); break;
      case "pfilter": S.profileFilter = el.dataset.f; render(); break;
      case "profileSave": {
        const p = S.drawer.profile;
        const n = { id: p.id || "p" + now(), order: p.order ?? S.profiles.length, name: $("#pf_name").value.trim() || "Profile", note: $("#pf_note").value, mode: $("#pf_mode").value, room: +$("#pf_room").value, cool: +$("#pf_cool").value, ttl: +$("#pf_ttl").value, hyst: +$("#pf_hyst").value, minOn: +$("#pf_minOn").value, minOff: +$("#pf_minOff").value, lag: +$("#pf_lag").value, tags: $("#pf_tags").value.split(",").map(x => x.trim()).filter(Boolean) };
        const i = S.profiles.findIndex(x => x.id === n.id); if (i >= 0) S.profiles[i] = n; else S.profiles.push(n);
        saveProfiles(); S.drawer = null; toast(t("saved"), "ok"); render(); break;
      }
      case "cfgSave": {
        const prev = { ...S.config };
        if (S.mode === "demo") { S.config = { ...S.configDraft }; Object.assign(S.demo.cfg, S.configDraft); toast(t("saved"), "ok", () => { S.config = prev; S.configDraft = { ...prev }; render(); }); render(); }
        else { try { await api("/config", { method: "PUT", body: S.configDraft }); S.config = await api("/config"); S.configDraft = { ...S.config }; toast(t("saved"), "ok", async () => { await api("/config", { method: "PUT", body: prev }); S.config = await api("/config"); S.configDraft = { ...S.config }; render(); }); render(); } catch (err) { toast(err.message, "bad"); } }
        break;
      }
      case "cfgExport": download("esp32heat-config.json", JSON.stringify(S.configDraft, null, 2)); break;
      case "cfgImport": S.modal = { type: "import" }; render(); break;
      case "importConfirm": {
        const f = $("#importFile").files[0]; if (!f) return; const txt = await f.text(); const j = JSON.parse(txt);
        if (S.mode === "demo") { S.configDraft = { ...S.configDraft, ...j }; S.config = { ...S.configDraft }; toast(t("saved"), "ok"); S.modal = null; render(); }
        else { await api("/config/import", { method: "POST", body: j }); S.config = await api("/config"); S.configDraft = { ...S.config }; S.modal = null; toast(t("saved"), "ok"); render(); }
        break;
      }
      case "cfgReset": S.modal = { type: "reset" }; render(); break;
      case "resetConfirm": {
        const v = $("#resetConfirm").value.trim().toUpperCase(); if (v !== "СБРОС" && v !== "RESET") { toast(t("confirmReset"), "warn"); return; }
        if (S.mode === "demo") { initDemo(); S.modal = null; toast(t("saved"), "ok"); render(); }
        else { await api("/config/factory-reset", { method: "POST" }); S.modal = null; toast(t("sent"), "warn"); setTimeout(() => location.reload(), 1500); }
        break;
      }
      case "scan": {
        if (S.mode === "demo") { S.scan.busy = true; render(); setTimeout(() => { S.scan.busy = false; render(); }, 1200); }
        else { await api("/net/wifi/scan", { method: "POST" }); S.scan = { busy: true, results: [] }; render(); setTimeout(async () => { S.scan = await api("/net/wifi/scan"); render(); }, 2500); }
        break;
      }
      case "pickSsid": { const w = $("#w_ssid"); if (w) w.value = el.dataset.ssid; break; }
      case "wifiSave": {
        const body = { ssid: $("#w_ssid").value, pass: $("#w_pass").value, dhcp: $("#w_dhcp").checked, ip: $("#w_ip").value, mask: $("#w_mask").value, gw: $("#w_gw").value, hostname: $("#w_host").value };
        if (S.mode === "demo") { S.wifi = { ...body, pass: "***" }; toast(t("saved"), "ok"); render(); }
        else { await api("/net/wifi", { method: "PUT", body }); S.wifi = await api("/net/wifi"); toast(t("saved"), "ok"); render(); }
        break;
      }
      case "otaUpload": uploadOta(); break;
      case "dismiss": S.toasts = S.toasts.filter(x => x.id !== el.dataset.id); renderToasts(); break;
      case "undo": { const x = S.toasts.find(x => x.id === el.dataset.id); if (x && x.undo) x.undo(); S.toasts = S.toasts.filter(x => x.id !== el.dataset.id); renderToasts(); break; }
    }
  } catch (err) { toast(err.message || t("error"), "bad"); }
});

document.addEventListener("input", e => {
  const el = e.target;
  if (el.dataset.quick) {
    const k = el.dataset.quick, kind = el.dataset.kind;
    S.quick[k] = el.type === "range" || el.type === "number" ? +el.value : el.value;
    const o = document.getElementById(el.id + "_o"); if (o) o.textContent = el.value;
    kind === "control" ? pushControl() : pushConfig();
  }
  if (el.dataset.cfg) {
    const k = el.dataset.cfg; const v = el.type === "checkbox" ? el.checked : el.type === "number" ? +el.value : el.value;
    S.configDraft[k] = v;
  }
  if (el.dataset.action === "pq") { S.profileQuery = el.value; render(); }
  if (el.dataset.action === "cq") { S.configQuery = el.value; render(); }
});
document.addEventListener("change", e => {
  const el = e.target;
  if (el.dataset.action === "lang") { S.lang = el.value; localStorage.setItem("heat.lang", S.lang); render(); }
  if (el.dataset.action === "psort") { S.profileSort = el.value; render(); }
  if (el.dataset.action === "cgroup") { S.configGroup = el.value; render(); }
  if (el.dataset.action === "csort") { S.configSort = el.value; render(); }
  if (el.id === "ota_bin") { S.otaFile = el.files[0] || null; render(); }
  if (el.id === "ota_sig") { S.otaSig = el.files[0] || null; render(); }
  if (el.dataset.quick || el.dataset.cfg) { S.interacting = false; if (renderQueued) render(); }
});
document.addEventListener("focusin", e => { if (e.target.dataset && (e.target.dataset.keep || e.target.dataset.quick || e.target.dataset.cfg)) S.interacting = true; });
document.addEventListener("focusout", e => { if (e.target.dataset && (e.target.dataset.keep || e.target.dataset.quick || e.target.dataset.cfg)) { S.interacting = false; if (renderQueued) render(); } });
document.addEventListener("keydown", e => { if (e.key === "Escape") { S.drawer = null; S.modal = null; render(); } if (e.key === "Enter" && $("#lp_pass")) { const b = $('[data-action="login"]'); if (b) b.click(); } });

let dragId = null;
document.addEventListener("dragstart", e => { const it = e.target.closest(".item[data-id]"); if (!it) return; dragId = it.dataset.id; it.classList.add("drag"); e.dataTransfer.effectAllowed = "move"; });
document.addEventListener("dragend", e => { const it = e.target.closest(".item"); if (it) it.classList.remove("drag"); });
document.addEventListener("dragover", e => { if (e.target.closest("#plist")) e.preventDefault(); });
document.addEventListener("drop", e => {
  const it = e.target.closest(".item[data-id]"); if (!it || !dragId || it.dataset.id === dragId) return; e.preventDefault();
  const from = S.profiles.findIndex(p => p.id === dragId), to = S.profiles.findIndex(p => p.id === it.dataset.id);
  const [m] = S.profiles.splice(from, 1); S.profiles.splice(to, 0, m); S.profiles.forEach((p, i) => p.order = i);
  saveProfiles(); dragId = null; render();
});

window.addEventListener("hashchange", () => { S.route = location.hash.slice(1) || "overview"; render(); });

(async function init() {
  S.route = location.hash.slice(1) || "overview";
  await detectDevice();
  if (S.mode === "demo") initDemo();
  render();
  setInterval(() => { S.tick++; if (S.mode === "demo") { demoTick(); renderDynamic(); } else pollDevice(); }, 1000);
  if (S.mode === "device" && S.csrf) connectWS();
})();

})();

function flameSvg(size = 30) {
  return `<svg width="${size}" height="${size}" viewBox="0 0 128 128" aria-hidden="true">
    <rect width="128" height="128" rx="28" fill="#12202c"/>
    <path d="M64 18c10 16 26 26 26 48a26 26 0 0 1-52 0c0-12 6-20 12-28 2 10 6 14 10 16-2-14 0-24 4-36z" fill="#ff6a2b"/>
    <path d="M64 40c7 12 17 18 17 33a17 17 0 0 1-34 0c0-10 5-16 10-22 1 7 4 10 7 11-1-9 0-15 0-22z" fill="#ffb020"/>
    <path d="M64 62c5 8 12 12 12 22a12 12 0 0 1-24 0c0-8 6-12 12-22z" fill="#fff3c4"/>
    <circle cx="98" cy="30" r="6" fill="#37d67a"/>
  </svg>`;
}