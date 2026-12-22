#include "ota_guard.h"

namespace ota {

BootResult boot_evaluate(const BootState& in) {
  BootState s = in;
  if (s.magic != BOOT_MAGIC || s.version != 1) {
    // Повреждённое/чужое состояние — считаем обычный старт, но нормализуем.
    s = BootState{};
    return { BootAction::NORMAL, s };
  }
  if (!s.pending) return { BootAction::NORMAL, s };

  s.attempts++;
  if (s.max_attempts == 0) s.max_attempts = 3;
  if (s.attempts > s.max_attempts) {
    s.pending = 0;
    s.attempts = 0;
    return { BootAction::ROLLBACK, s };
  }
  return { BootAction::CONTINUE_PENDING, s };
}

BootState pending_start(uint32_t max_attempts) {
  BootState s;
  s.pending = 1;
  s.attempts = 0;
  s.max_attempts = max_attempts ? max_attempts : 3;
  return s;
}

BootState confirmed_state() {
  BootState s;
  s.pending = 0;
  s.attempts = 0;
  return s;
}

void HealthGate::begin(uint32_t now_ms, uint32_t window_ms, uint32_t need_ticks) {
  start_ms_ = now_ms;
  window_ms_ = window_ms ? window_ms : 60000;
  need_ticks_ = need_ticks ? need_ticks : 1;
  ticks_ = 0;
  confirmed_ = false;
}

void HealthGate::tick(uint32_t now_ms, bool config_ok) {
  (void)now_ms;
  if (confirmed_) return;
  if (!config_ok) { ticks_ = 0; return; }
  ticks_++;
  if (ticks_ >= need_ticks_) confirmed_ = true;
}

bool HealthGate::window_expired(uint32_t now_ms) const {
  return !confirmed_ && (now_ms - start_ms_) >= window_ms_;
}

bool policy_allows(const Policy& p, const char** reason) {
  if (!p.maint_mode)          { *reason = "E_NOT_MAINT";   return false; }
  if (p.gas_on)               { *reason = "E_HEAT_ACTIVE"; return false; }
  if (p.faults != 0)          { *reason = "E_FAULT_ACTIVE";return false; }
  if (p.image_size == 0)      { *reason = "E_SIZE";        return false; }
  if (p.image_size > p.max_size) { *reason = "E_TOO_BIG";  return false; }
  if (!p.sig_present)         { *reason = "E_NO_SIG";      return false; }
  *reason = nullptr;
  return true;
}

void Session::begin(uint32_t expected_size) {
  h_.begin();
  exp_ = expected_size;
  got_ = 0;
  for (int i = 0; i < 32; i++) dig_[i] = 0;
  st_ = expected_size ? SessionState::UPLOADING : SessionState::FAILED;
}

bool Session::feed(const uint8_t* data, size_t len) {
  if (st_ != SessionState::UPLOADING) return false;
  if (!data && len) { st_ = SessionState::FAILED; return false; }
  if (got_ + len > exp_) { st_ = SessionState::FAILED; return false; }
  if (len) h_.update(data, len);
  got_ += (uint32_t)len;
  if (got_ == exp_) st_ = SessionState::VERIFYING;
  return true;
}

bool Session::finish(const uint8_t expected_sha[32]) {
  if (st_ != SessionState::VERIFYING || !expected_sha) return false;
  h_.finish(dig_);
  st_ = cryptoutil::ct_equal(dig_, expected_sha, 32) ? SessionState::VERIFIED
                                                     : SessionState::FAILED;
  return st_ == SessionState::VERIFIED;
}

} // namespace ota