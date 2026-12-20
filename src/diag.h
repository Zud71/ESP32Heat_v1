// src/diag.h
#pragma once
#include <stdint.h>

struct DiagCfg {
  float v_closed_max = 20, v_open_min = 150, emf_min = 250;
  float contact_base = 8, contact_warn_x = 2.0f;
};
struct DiagSnapshot {
  bool available = false;
  float v_contact_mv = 0, emf_mv = 0;
  bool flame = false, welded = false, closed_ok = false, degraded = false, no_current = false;
};
void diag_configure(const DiagCfg& c);
void diag_init();
void diag_task(void*);
void diag_set_gas_cmd(bool on);
DiagSnapshot diag_get();