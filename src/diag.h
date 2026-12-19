// src/diag.h
#pragma once
#include <stdint.h>
struct DiagSnapshot {
  bool available = false;
  float v_contact_mv = 0, emf_mv = 0;
  bool flame = false, welded = false, closed_ok = false, degraded = false, no_current = false;
};
void diag_init();
void diag_task(void*);
void diag_set_gas_cmd(bool on);
DiagSnapshot diag_get();