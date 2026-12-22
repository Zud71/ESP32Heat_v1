#!/usr/bin/env python3
"""Локальный макет устройства для разработки SPA без ESP32.
Реализует HTTP-контракт docs/openapi.yaml и симулирует котёл.
Только для разработки. Логин: admin / admin123.
Запуск: python tools/mock_server.py  ->  http://localhost:8080
"""
import json, os, threading, time, uuid, math
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from urllib.parse import urlparse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WWW = os.path.join(ROOT, "data", "www")
PORT = int(os.environ.get("PORT", "8080"))
LOCK = threading.Lock()
SESSIONS = {}
PASSWORD = "admin123"

CONFIG = {
    "cfg.version": 1, "ctrl.mode": "AUTO", "ctrl.source": "ROOM",
    "room.setpoint": 22.0, "room.hyst": 0.3, "room.pi.kp": 10.0, "room.pi.ti": 1500,
    "room.pi.sample": 60, "room.pi.deadband": 0.2, "room.pi.trim": 15.0, "room.fallback": "COOLANT_FIXED",
    "cool.setpoint": 55.0, "cool.hyst": 5.0, "cool.min": 33.0, "cool.max": 80.0,
    "cool.alarm": 87.0, "cool.alarm_clear": 75.0, "cool.min_maintain_always": False,
    "inner.mode": "HYST", "inner.period": 1200, "relay.min_on": 300, "relay.min_off": 300,
    "relay.max_starts_h": 6, "pump.lead": 60, "pump.lag": 300, "pump.exercise_s": 30, "pump.exercise_d": 7,
    "weather.enabled": True, "weather.base": 33.0, "weather.k": 1.0, "weather.ref": 0.0,
    "weather.tau": 1800, "weather.stale": 3600, "weather.sp_hyst": 2.0,
    "frost.enabled": True, "frost.on": 5.0, "frost.hyst": 2.0, "frost.target": 45.0,
    "sensor.ow_period": 5, "sensor.ow_retry": 3, "sensor.boiler_fail_tries": 3,
    "sensor.stuck_timeout": 1800, "sensor.stale_room": 900,
    "cross.delta": 15.0, "cross.delay": 120, "flow.dt_low": 2.0, "flow.dt_high": 30.0, "flow.rate": 3.0,
    "flow.settle_pump": 300, "flow.settle_burn": 180,
    "diag.ne_dT": 3.0, "diag.ne_t": 300, "diag.v_closed_max": 20.0, "diag.v_open_min": 150.0,
    "diag.emf_flame_min": 250.0, "diag.emf_delay": 60, "diag.contact_base": 8.0,
    "diag.contact_warn_x": 2.0, "diag.required": False,
}

WIFI = {"ssid": "HomeIoT", "pass": "***", "dhcp": True, "ip": "192.168.1.50",
        "mask": "255.255.255.0", "gw": "192.168.1.1", "hostname": "esp32heat"}
SCAN = {"busy": False, "results": [
    {"ssid": "HomeIoT", "rssi": -58, "secure": True},
    {"ssid": "HomeIoT_5G", "rssi": -66, "secure": True},
    {"ssid": "Neighbor", "rssi": -81, "secure": True},
    {"ssid": "Guest", "rssi": -88, "secure": False}]}

PLANT = {"tw": 20.0, "room": 16.0, "out": -5.0, "gas": False, "pump": False,
         "gas_on": 0.0, "gas_off": 0.0, "mode": "AUTO", "room_sp": 22.0, "cool_sp": 55.0,
         "ttl": 0, "trim": 0.0, "faults": set(), "mains": True, "boiler_ok": True,
         "cyc_gas": 1284, "cyc_pump": 932, "h_gas": 412.6, "h_pump": 690.2, "uptime": 3723}
OTA = {"phase": 0, "received": 0, "expected": 0, "pending": False, "attempts": 0,
       "max_attempts": 3, "health_confirmed": True, "health_ticks": 10, "pubkeys": 1,
       "max_image_size": 4194304, "restart_pending": False, "rolled_back": False}


def simulate():
    p = PLANT; c = CONFIG
    t = time.time()
    target = max(33.0, min(80.0, c["weather.base"] + c["weather.k"] * max(0.0, -p["out"]) + p["trim"]))
    hyst = c["cool.hyst"]
    demand = (p["boiler_ok"] and p["mains"] and not p["faults"]
              and p["mode"] in ("AUTO", "MANUAL")
              and (p["tw"] < target - hyst / 2 or (p["gas"] and p["tw"] < target + hyst / 2)))
    if demand and not p["gas"] and t - p["gas_off"] >= c["relay.min_off"]:
        p["gas"] = True; p["gas_on"] = t; p["cyc_gas"] += 1
    if not demand and p["gas"] and t - p["gas_on"] >= c["relay.min_on"]:
        p["gas"] = False; p["gas_off"] = t
    if not p["mains"]:
        p["gas"] = False
    p["pump"] = p["gas"] or (t - p["gas_off"] < c["pump.lag"])
    q_rad = 250.0 * max(0.0, p["tw"] - p["room"]) if p["pump"] else 0.0
    q_in = 20000.0 if p["gas"] else 0.0
    p["tw"] += (q_in - q_rad - 50.0 * (p["tw"] - 25.0)) / 418600.0
    p["room"] += (q_rad - 150.0 * (p["room"] - p["out"])) / 1e7
    p["trim"] = max(-15.0, min(15.0, p["trim"] + (p["room_sp"] - p["room"]) * 0.002))
    if p["tw"] >= c["cool.alarm"]:
        p["faults"].add("E_BOILER_OVERTEMP")
    if not p["boiler_ok"]:
        p["faults"].add("E_SENSOR_BOILER")
    else:
        p["faults"].discard("E_SENSOR_BOILER")
    p["h_gas"] += (1 / 3600) if p["gas"] else 0
    p["h_pump"] += (1 / 3600) if p["pump"] else 0
    p["uptime"] += 1
    return target, q_rad


def snapshot():
    with LOCK:
        target, q_rad = simulate()
        p = PLANT
        fsm = 8 if p["faults"] else (4 if p["gas"] else (5 if p["pump"] else 2))
        state = {
            "ts": p["uptime"], "fsm": fsm, "t_boiler": round(p["tw"], 2),
            "t_supply": round(p["tw"] - 0.5, 2), "t_return": round(p["tw"] - q_rad / 628.0, 2),
            "t_out": p["out"], "t_room": round(p["room"], 2), "cool_target": round(target, 1),
            "pi_trim": round(p["trim"], 2), "gas": p["gas"], "pump": p["pump"], "mains": p["mains"],
            "permit": not p["faults"] and p["mains"] and p["boiler_ok"],
            "permit_mask": 1 if p["faults"] else 0, "diag_available": True, "flame": p["mains"],
            "emf_mv": 420 if p["mains"] else 0, "v_contact_mv": 7.4 if p["gas"] else 410,
            "gas_cycles": p["cyc_gas"], "pump_cycles": p["cyc_pump"],
            "gas_hours": round(p["h_gas"], 2), "pump_hours": round(p["h_pump"], 2),
            "maint_left_s": 1740 if p["mode"] == "MAINT" else 0, "faults": sorted(p["faults"])}
        control = {"mode": p["mode"], "room_setpoint": p["room_sp"], "cool_setpoint": p["cool_sp"],
                   "cool_target": round(target, 1), "fsm": fsm, "gas": p["gas"], "pump": p["pump"],
                   "permit": state["permit"], "permit_mask": state["permit_mask"],
                   "override_active": p["ttl"] > 0, "override_left_s": p["ttl"],
                   "maint_left_s": state["maint_left_s"], "faults": state["faults"]}
        return state, control


def loop():
    while True:
        snapshot()
        time.sleep(1)


MIME = {".html": "text/html; charset=utf-8", ".js": "application/javascript; charset=utf-8",
        ".css": "text/css; charset=utf-8", ".svg": "image/svg+xml",
        ".webmanifest": "application/manifest+json", ".json": "application/json"}


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        pass

    def _json(self, obj, code=200, extra=None):
        if code in (204, 304):
            self.send_response(code)
            for k, v in (extra or {}).items():
                self.send_header(k, v)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def _body(self):
        n = int(self.headers.get("Content-Length", "0"))
        return self.rfile.read(n) if n else b""

    def _session(self):
        cookie = self.headers.get("Cookie", "")
        for part in cookie.split(";"):
            if part.strip().startswith("sid="):
                sid = part.strip()[4:]
                return SESSIONS.get(sid)
        return None

    def _auth(self, mutating):
        s = self._session()
        if not s:
            return False
        if mutating and self.headers.get("X-CSRF-Token") != s["csrf"]:
            return False
        return True

    def _static(self, path):
        if path == "/":
            path = "/index.html"
        fp = os.path.normpath(os.path.join(WWW, path.lstrip("/")))
        if not fp.startswith(WWW) or not os.path.isfile(fp):
            self._json({"code": "E_NOTFOUND", "message": "not found"}, 404)
            return
        ext = os.path.splitext(fp)[1]
        data = open(fp, "rb").read()
        self.send_response(200)
        self.send_header("Content-Type", MIME.get(ext, "application/octet-stream"))
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-cache" if ext == ".html" else "public, max-age=3600")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path = urlparse(self.path).path
        if not path.startswith("/api/"):
            return self._static(path)
        if path != "/api/v1/auth/login" and not self._auth(False):
            return self._json({"code": "E_AUTH", "message": "unauthorized"}, 401)
        state, control = snapshot()
        if path == "/api/v1/state":
            return self._json(state)
        if path == "/api/v1/control":
            return self._json(control)
        if path == "/api/v1/config":
            with LOCK:
                return self._json(CONFIG)
        if path == "/api/v1/config/export":
            with LOCK:
                return self._json(CONFIG, 200, {"Content-Disposition": "attachment; filename=esp32heat-config.json"})
        if path == "/api/v1/net/status":
            return self._json({"sta": "connected", "ip": "192.168.1.50", "rssi": -62, "ap": False,
                               "ap_ssid": "ESP32Heat-A1B2", "ap_ip": "192.168.4.1", "ap_clients": 0,
                               "mdns": "esp32heat.local"})
        if path == "/api/v1/net/wifi":
            return self._json(WIFI)
        if path == "/api/v1/net/wifi/scan":
            return self._json(SCAN)
        if path == "/api/v1/ota/status":
            return self._json(OTA)
        if path == "/api/v1/system/info":
            return self._json({"device_id": "A1B2", "name": "ESP32Heat", "fw_version": "0.1.0-mock",
                               "api_version": "v1", "chip": "ESP32-S3", "cores": 2, "freq_mhz": 240,
                               "flash_mb": 16, "psram_mb": 8, "reset_reason": 1,
                               "uptime_s": PLANT["uptime"], "build_date": "mock"})
        if path == "/api/v1/system/health":
            return self._json({"ok": not PLANT["faults"], "faults": sorted(PLANT["faults"]),
                               "sd": "ok", "heap_free": 142000, "heap_min": 118000})
        if path == "/api/v1/system/metrics":
            return self._json({"heap_free": 142000, "heap_min": 118000, "psram_free": 6200000,
                               "wifi_rssi": -62, "wifi_reconnects": 2, "sd_errors": 0,
                               "relay_gas_cycles": PLANT["cyc_gas"], "relay_pump_cycles": PLANT["cyc_pump"],
                               "relay_gas_hours": round(PLANT["h_gas"], 2),
                               "relay_pump_hours": round(PLANT["h_pump"], 2), "sessions": len(SESSIONS)})
        return self._json({"code": "E_NOTFOUND", "message": "not found"}, 404)

    def do_POST(self):
        global PASSWORD
        path = urlparse(self.path).path
        raw = self._body()

        if path == "/api/v1/auth/login":
            try:
                b = json.loads(raw or b"{}")
            except Exception:
                b = {}
            if b.get("user") == "admin" and b.get("pass") == PASSWORD:
                sid = uuid.uuid4().hex; csrf = uuid.uuid4().hex
                SESSIONS[sid] = {"csrf": csrf}
                return self._json({"csrf": csrf, "expires_in": 86400, "must_change_password": False},
                                  200, {"Set-Cookie": f"sid={sid}; HttpOnly; SameSite=Strict; Path=/"})
            return self._json({"code": "E_AUTH", "message": "invalid credentials"}, 401)

        if not self._auth(True):
            return self._json({"code": "E_AUTH", "message": "unauthorized"}, 401)

        if path == "/api/v1/auth/logout":
            cookie = self.headers.get("Cookie", "")
            for part in cookie.split(";"):
                if part.strip().startswith("sid="):
                    SESSIONS.pop(part.strip()[4:], None)
            return self._json({}, 204)

        if path == "/api/v1/auth/password":
            try:
                b = json.loads(raw or b"{}")
            except Exception:
                b = {}
            if b.get("old") != PASSWORD or len(b.get("new", "")) < 8:
                return self._json({"code": "E_BAD", "message": "bad password"}, 400)
            PASSWORD = b["new"]; SESSIONS.clear()
            return self._json({}, 204)

        if path == "/api/v1/control/stop":
            with LOCK:
                PLANT["mode"] = "OFF"; PLANT["gas"] = False; PLANT["ttl"] = 0
            return self._json({"accepted": True, "mode": "OFF"}, 202)

        if path == "/api/v1/control/ack":
            with LOCK:
                cleared = sorted(PLANT["faults"])
                PLANT["faults"].clear()
                PLANT["tw"] = min(PLANT["tw"], 70)
            return self._json({"cleared": cleared, "remaining": []})

        if path == "/api/v1/control/override/clear":
            with LOCK:
                PLANT["mode"] = CONFIG["ctrl.mode"]; PLANT["ttl"] = 0
            return self._json({"accepted": True}, 202)

        if path == "/api/v1/net/wifi/scan":
            SCAN["busy"] = True
            threading.Timer(1.5, lambda: SCAN.update(busy=False)).start()
            return self._json({"started": True}, 202)

        if path == "/api/v1/config/factory-reset":
            return self._json({"accepted": True}, 202)

        if path == "/api/v1/config/import":
            try:
                return self.do_PUT(config_override=json.loads(raw or b"{}"))
            except Exception:
                return self._json({"code": "E_BAD", "message": "bad json"}, 400)

        # Только mock: на реальном устройстве MAINT включается двойным нажатием кнопки.
        if path == "/api/v1/dev/maint":
            with LOCK:
                PLANT["mode"] = "OFF" if PLANT["mode"] == "MAINT" else "MAINT"
                PLANT["gas"] = False
                mode = PLANT["mode"]
            return self._json({"mode": mode})

        if path == "/api/v1/ota/upload":
            if not self.headers.get("X-OTA-Sig"):
                return self._json({"code": "E_NO_SIG", "message": "missing signature"}, 400)
            if PLANT["mode"] != "MAINT":
                return self._json({"code": "E_NOT_MAINT", "message": "enter MAINTENANCE"}, 409)
            OTA.update(phase=3, received=len(raw), expected=len(raw),
                       pending=True, restart_pending=True)
            threading.Timer(2.0, lambda: OTA.update(
                phase=0, pending=False, restart_pending=False, health_confirmed=True)).start()
            return self._json({"accepted": True, "size": len(raw), "restart_in_ms": 2000})

        return self._json({"code": "E_NOTFOUND", "message": "not found"}, 404)

    def do_PUT(self, config_override=None):
        path = urlparse(self.path).path
        if not self._auth(True):
            return self._json({"code": "E_AUTH", "message": "unauthorized"}, 401)
        raw = self._body()
        try:
            b = config_override if config_override is not None else json.loads(raw or b"{}")
        except Exception:
            return self._json({"code": "E_BAD", "message": "bad json"}, 400)
        if path == "/api/v1/control":
            with LOCK:
                if "mode" in b:
                    if b["mode"] == "MAINT":
                        return self._json({"code": "E_LOCAL_ONLY", "message": "local only"}, 403)
                    PLANT["mode"] = b["mode"]
                if "room_setpoint" in b:
                    v = float(b["room_setpoint"])
                    if not 5 <= v <= 30:
                        return self._json({"code": "E_BAD", "message": "room_setpoint 5..30"}, 400)
                    PLANT["room_sp"] = v; CONFIG["room.setpoint"] = v
                if "cool_setpoint" in b:
                    v = float(b["cool_setpoint"])
                    if not 33 <= v <= 85:
                        return self._json({"code": "E_BAD", "message": "cool_setpoint 33..85"}, 400)
                    PLANT["cool_sp"] = v; CONFIG["cool.setpoint"] = v
                if "ttl_s" in b:
                    PLANT["ttl"] = int(b["ttl_s"])
            return self._json({"accepted": True}, 202)
        if path in ("/api/v1/config", "/api/v1/config/import"):
            with LOCK:
                for k, v in b.items():
                    if k == "cfg.version":
                        continue
                    if k not in CONFIG:
                        return self._json({"code": "E_BAD", "message": f"unknown key {k}"}, 400)
                    CONFIG[k] = v
                if not (CONFIG["cool.min"] <= CONFIG["cool.setpoint"] <= CONFIG["cool.max"] < CONFIG["cool.alarm"]):
                    return self._json({"code": "E_INVARIANT", "message": "cool limits violated"}, 400)
                PLANT["room_sp"] = CONFIG["room.setpoint"]; PLANT["cool_sp"] = CONFIG["cool.setpoint"]
            return self._json({"ok": True})
        if path == "/api/v1/net/wifi":
            WIFI.update({k: b[k] for k in b if k in WIFI})
            WIFI["pass"] = "***"
            return self._json({"ok": True})
        return self._json({"code": "E_NOTFOUND", "message": "not found"}, 404)


if __name__ == "__main__":
    threading.Thread(target=loop, daemon=True).start()
    print(f"ESP32Heat mock  ->  http://localhost:{PORT}   (admin / admin123)")
    ThreadingHTTPServer(("0.0.0.0", PORT), H).serve_forever()