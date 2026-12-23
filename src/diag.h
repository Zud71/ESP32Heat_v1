#pragma once
#include <stdint.h>

struct DiagCfg {
  float emf_min = 250;      // мВ, порог наличия пламени запальника
};

// Измеряется только ЭДС термогенератора на внутреннем ADC (GPIO8).
// Напряжение на контакте реле больше не измеряется: диагностика контакта
// делается по температуре (E_RELAY_NO_EFFECT и детектор несанкционированного нагрева).
// Поля v_contact_mv/welded/closed_ok/degraded/no_current оставлены для совместимости
// API и всегда возвращают «не измерено».
struct DiagSnapshot {
  bool available = true;
  float emf_mv = 0;
  float v_contact_mv = 0;
  bool flame = false, welded = false, closed_ok = false, degraded = false, no_current = false;
};

void diag_configure(const DiagCfg& c);
void diag_init();
void diag_task(void*);
void diag_set_gas_cmd(bool on);
DiagSnapshot diag_get();