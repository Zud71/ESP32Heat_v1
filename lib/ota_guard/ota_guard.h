#pragma once
#include <stdint.h>
#include <stddef.h>
#include "../crypto_util/crypto_util.h"

namespace ota {

// ---------------- Boot guard ----------------
// Ардуиновский bootloader собран без APP_ROLLBACK_ENABLE, поэтому откат
// делаем программно: счётчик загрузок неподтверждённого образа.
// Состояние персистится прошивкой в NVS; модуль остаётся чистым и тестируемым.

constexpr uint32_t BOOT_MAGIC = 0x4F544147u;  // 'OTAG'

struct BootState {
  uint32_t magic = BOOT_MAGIC;
  uint32_t version = 1;
  uint32_t pending = 0;        // 1 = образ ещё не подтверждён
  uint32_t attempts = 0;       // загрузок неподтверждённого образа
  uint32_t max_attempts = 3;
};

enum class BootAction : uint8_t {
  NORMAL,            // обычный старт, откат не нужен
  CONTINUE_PENDING,  // грузим новый образ, счётчик увеличен
  ROLLBACK           // попытки исчерпаны -> вернуть предыдущий слот
};

struct BootResult { BootAction action; BootState next; };

// Вызывать ОЧЕНЬ рано в setup(), до тяжёлой инициализации:
// если образ падает на инициализации, счётчик всё равно успеет увеличиться.
BootResult boot_evaluate(const BootState& in);

// Состояние, записываемое ПЕРЕД перезагрузкой в новый образ.
BootState pending_start(uint32_t max_attempts);

// Состояние после подтверждения работоспособности.
BootState confirmed_state();

// ---------------- Health gate ----------------
// Критерий подтверждения намеренно мягкий: конфиг загружен и цикл управления
// тикает. Отсутствие датчиков НЕ блокирует подтверждение — иначе плата без
// железа уходила бы в вечный откат.
class HealthGate {
public:
  void begin(uint32_t now_ms, uint32_t window_ms, uint32_t need_ticks);
  void tick(uint32_t now_ms, bool config_ok);
  bool confirmed() const { return confirmed_; }
  bool window_expired(uint32_t now_ms) const;
  uint32_t ticks() const { return ticks_; }
private:
  uint32_t start_ms_ = 0, window_ms_ = 60000, need_ticks_ = 10, ticks_ = 0;
  bool confirmed_ = false;
};

// ---------------- Политика допуска OTA ----------------
struct Policy {
  bool maint_mode = false;
  bool gas_on = false;
  uint32_t faults = 0;
  uint32_t image_size = 0;
  uint32_t max_size = 0;
  bool sig_present = false;
};

bool policy_allows(const Policy& p, const char** reason);

// ---------------- Сессия загрузки ----------------
enum class SessionState : uint8_t { IDLE, UPLOADING, VERIFYING, VERIFIED, FAILED };

class Session {
public:
  void begin(uint32_t expected_size);
  bool feed(const uint8_t* data, size_t len);
  bool finish(const uint8_t expected_sha[32]);
  SessionState state() const { return st_; }
  uint32_t received() const { return got_; }
  uint32_t expected() const { return exp_; }
  const uint8_t* digest() const { return dig_; }
private:
  cryptoutil::Sha256 h_;
  uint32_t exp_ = 0, got_ = 0;
  uint8_t dig_[32] = {0};
  SessionState st_ = SessionState::IDLE;
};

} // namespace ota