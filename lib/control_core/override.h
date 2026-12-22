#pragma once
#include "control_core.h"

namespace heat {

// Приоритеты источников по ТЗ: меньше число = выше приоритет.
enum class CmdSource : uint8_t { STOP = 1, LOCAL = 5, HA = 6, SMS = 7, SCHEDULE = 8 };

struct Override {
  bool active = false;
  uint32_t expires_ms = 0;     // только при active; 0 = бессрочно
  uint8_t priority = 255;      // источник, удерживающий оверрайд
  bool has_mode = false;    Mode mode = Mode::AUTO;
  bool has_room_sp = false; float room_sp = 22.0f;
  bool has_cool_sp = false; float cool_sp = 55.0f;

  bool expired(uint32_t now_ms) const {
    return active && expires_ms != 0 && now_ms >= expires_ms;
  }
};

enum class CmdType : uint8_t { NONE, SET, CLEAR, STOP };

struct ControlCommand {
  CmdType type = CmdType::NONE;
  Override ov;
  uint32_t ttl_ms = 0;
  uint8_t priority = (uint8_t)CmdSource::LOCAL;
};

// Команда принимается, если оверрайд неактивен/истёк, либо приоритет не ниже текущего.
bool command_allowed(const Override& cur, const ControlCommand& cmd, uint32_t now_ms);

Override apply_command(const Override& cur, const ControlCommand& cmd, uint32_t now_ms);
void apply_override(Config& eff, const Override& ov);

} // namespace heat