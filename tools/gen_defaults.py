#!/usr/bin/env python3
"""Генерация из docs/config.schema.json:
   lib/control_core/core_cfg_map.h   — X-macro маппинг JSON-ключ -> NVS -> поле Config
   lib/control_core/core_cfg_check.h — static_assert дефолтов (ловит дрейф на компиляции)
   web/src/config.generated.ts       — дефолты и диапазоны для UI
Запуск: python tools/gen_defaults.py [--check]
"""
import json, re, sys, pathlib, argparse

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCHEMA = ROOT / "docs/config.schema.json"
CORE_H = ROOT / "lib/control_core/control_core.h"

# kind: F=float, U=uint32_t, C=uint8_t, B=bool, E=enum(хранится как uchar)
MAP = {
    "ctrl.mode": ("mode", "E"), "ctrl.source": ("source", "E"),
    "room.setpoint": ("room_sp", "F"), "room.hyst": ("room_hyst", "F"),
    "room.pi.kp": ("pi_kp", "F"), "room.pi.ti": ("pi_ti", "U"),
    "room.pi.sample": ("pi_sample", "U"), "room.pi.deadband": ("pi_db", "F"),
    "room.pi.trim": ("pi_trim", "F"), "room.fallback": ("room_fallback", "E"),
    "cool.setpoint": ("cool_sp", "F"), "cool.hyst": ("cool_hyst", "F"),
    "cool.min": ("cool_min", "F"), "cool.max": ("cool_max", "F"),
    "cool.alarm": ("cool_alarm", "F"), "cool.alarm_clear": ("cool_alarm_clr", "F"),
    "cool.min_maintain_always": ("min_always", "B"),
    "inner.mode": ("inner", "E"), "inner.period": ("inner_period", "U"),
    "relay.min_on": ("min_on", "U"), "relay.min_off": ("min_off", "U"),
    "relay.max_starts_h": ("max_starts_h", "C"),
    "pump.lead": ("pump_lead", "U"), "pump.lag": ("pump_lag", "U"),
    "pump.exercise_s": ("pump_ex_s", "U"), "pump.exercise_d": ("pump_ex_d", "U"),
    "weather.enabled": ("wx_en", "B"), "weather.base": ("wx_base", "F"),
    "weather.k": ("wx_k", "F"), "weather.ref": ("wx_ref", "F"),
    "weather.tau": ("wx_tau", "U"), "weather.stale": ("wx_stale", "U"),
    "weather.sp_hyst": ("wx_sp_hyst", "F"),
    "frost.enabled": ("frost_en", "B"), "frost.on": ("frost_on", "F"),
    "frost.hyst": ("frost_hyst", "F"), "frost.target": ("frost_target", "F"),
    "sensor.ow_period": ("ow_period", "U"), "sensor.ow_retry": ("ow_retry", "U"),
    "sensor.boiler_fail_tries": ("boiler_fail_tries", "U"),
    "sensor.stuck_timeout": ("stuck_timeout", "U"), "sensor.stale_room": ("stale_room", "U"),
    "cross.delta": ("cross_dT", "F"), "cross.delay": ("cross_delay", "U"),
    "flow.dt_low": ("flow_dt_low", "F"), "flow.dt_high": ("flow_dt_high", "F"),
    "flow.rate": ("flow_rate", "F"), "flow.settle_pump": ("settle_pump", "U"),
    "flow.settle_burn": ("settle_burn", "U"),
    "diag.ne_dT": ("ne_dT", "F"), "diag.ne_t": ("ne_t", "U"),
    "diag.v_closed_max": ("v_closed_max", "F"), "diag.v_open_min": ("v_open_min", "F"),
    "diag.emf_flame_min": ("emf_min", "F"), "diag.emf_delay": ("emf_delay", "U"),
    "diag.contact_base": ("contact_base", "F"), "diag.contact_warn_x": ("contact_warn_x", "F"),
    "diag.required": ("diag_required", "B"),
}

# Ключи этапов P1+ — присутствуют в схеме, но пока не в Config.
DEFERRED = {
    "cfg.version", "room.agg", "room.outlier", "room.quorum",
    "cool.return_warn_en", "cool.return_warn",
    "night.enabled", "night.start", "night.end", "night.delta",
    "sensor.stale_ble", "sensor.stale_ha", "sensor.stale_out",
    "buzzer.enabled", "buzzer.quiet_start", "buzzer.quiet_end", "buzzer.ack_timeout",
    "net.hostname", "net.dhcp", "net.ssid", "net.pass", "net.ip", "net.mask", "net.gw",
    "net.ap_fallback_min", "net.ap_timeout",
    "log.interval", "log.raw_days", "log.hourly_days",
    "gsm.enabled", "gsm.rate_min", "gsm.rate_hour", "gsm.allow_start", "gsm.sim_pin",
    "gsm.secret", "gsm.whitelist", "gsm.notify_power", "gsm.notify_fault", "gsm.quiet",
    "mqtt.enabled", "mqtt.host", "mqtt.port", "mqtt.user", "mqtt.pass", "mqtt.prefix",
    "mqtt.interval", "mqtt.discovery", "mqtt.stale",
    "time.ntp1", "time.ntp2", "time.tz", "time.rtc_en",
    "sys.name", "sys.auth_enabled", "sys.user", "sys.pass_hash", "sys.lang",
    "sys.reboot_sched", "sys.reboot_time",
    "ota.allow_url", "ota.require_sig", "sensors", "schedule",
}


def config_fields():
    txt = CORE_H.read_text(encoding="utf-8")
    m = re.search(r"struct Config \{(.*?)\n\};", txt, re.S)
    if not m:
        sys.exit("FAIL: не найден struct Config в control_core.h")
    return set(re.findall(r"(\w+)\s*=", m.group(1)))


def lit(kind, val, prop):
    if kind == "F":
        return f"{float(val)}f"
    if kind in ("U", "C"):
        return str(int(val))
    if kind == "B":
        return "true" if val else "false"
    if kind == "E":
        return str(prop["enum"].index(val))   # порядок enum в схеме == порядок в C++
    raise ValueError(kind)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="не писать, а проверить актуальность")
    args = ap.parse_args()

    schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
    props = schema["properties"]
    fields = config_fields()
    errors = []

    unknown = set(props) - set(MAP) - DEFERRED
    if unknown:
        errors.append(f"ключи схемы без маппинга и не в DEFERRED: {sorted(unknown)}")
    for k, (fld, _) in MAP.items():
        if k not in props:
            errors.append(f"маппинг ссылается на отсутствующий ключ схемы: {k}")
        if fld not in fields:
            errors.append(f"поле Config отсутствует: {fld} (ключ {k})")
    if errors:
        sys.exit("FAIL:\n  " + "\n  ".join(errors))

    ver = schema["x-cfg-version"]
    groups = {t: [] for t in "FUCBE"}
    checks, ts_def, ts_rng = [], [], []

    for k, (fld, kind) in MAP.items():
        p = props[k]
        ns, key = p["x-nvs"].split(":")
        if len(ns) > 15 or len(key) > 15:
            sys.exit(f"FAIL: NVS лимит 15 символов нарушен: {p['x-nvs']}")
        d = lit(kind, p["default"], p)
        groups[kind].append(f'  X("{k}","{ns}","{key}",{fld},{d}) \\')
        cmp = f"(uint8_t)Config{{}}.{fld}" if kind == "E" else f"Config{{}}.{fld}"
        checks.append(f'static_assert({cmp} == {d}, "schema drift: {k}");')
        ts_def.append(f'  "{k}": {json.dumps(p["default"], ensure_ascii=False)},')
        rng = {x: p[x] for x in ("minimum", "maximum", "enum", "x-unit") if x in p}
        ts_rng.append(f'  "{k}": {json.dumps(rng, ensure_ascii=False)},')

    map_h = ["#pragma once", "// GENERATED by tools/gen_defaults.py — DO NOT EDIT",
             f"#define HEAT_CFG_VERSION {ver}", ""]
    for kind in "FUCBE":
        entries = groups[kind]
        map_h.append(f"#define HEAT_CFG_{kind}(X)" + (" \\" if entries else ""))
        for i, e in enumerate(entries):
            map_h.append("  " + e + (" \\" if i < len(entries) - 1 else ""))
        if not entries:
            map_h.append("  /* empty */")
        map_h.append("")
    out_text = "\n".join(map_h).rstrip() + "\n"

    check_h = "\n".join(["#pragma once", "// GENERATED — DO NOT EDIT", '#include "control_core.h"',
                         "namespace heat { namespace cfgcheck {",
                         f"static_assert(HEAT_CFG_VERSION == {ver}, \"cfg version\");"] + checks +
                        ["}} // namespace heat::cfgcheck", ""])
    check_h = check_h.replace('#include "control_core.h"',
                              '#include "control_core.h"\n#include "core_cfg_map.h"')

    ts = "\n".join(["// GENERATED by tools/gen_defaults.py — DO NOT EDIT",
                    "export const CFG_DEFAULTS = {", *ts_def, "} as const;", "",
                    "export const CFG_META = {", *ts_rng, "} as const;", ""])

    out = {
        ROOT / "lib/control_core/core_cfg_map.h": map_h,
        ROOT / "lib/control_core/core_cfg_check.h": check_h,
        ROOT / "web/src/config.generated.ts": ts,
    }
    drift = []
    for path, content in out.items():
        if args.check:
            old = path.read_text(encoding="utf-8") if path.exists() else ""
            if old != content:
                drift.append(str(path.relative_to(ROOT)))
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(out_text, encoding="utf-8")
            print("GEN", path.relative_to(ROOT))
    if drift:
        sys.exit("FAIL: устаревшие generated-файлы:\n  " + "\n  ".join(drift))
    print("OK: схема и код синхронны")


if __name__ == "__main__":
    main()