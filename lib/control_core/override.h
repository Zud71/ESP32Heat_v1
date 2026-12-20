#pragma once
#include "control_core.h"

namespace heat {

// Runtime-переопределение режима/уставок. Не персистится, живёт до сброса или истечения TTL.
struct Override {
  bool active = false;
  uint32_t expires_ms = 0;     // только при active; 0 = бессрочно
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
  Override ov;         // для SET: какие поля заданы
  uint32_t ttl_ms = 0; // 0 = бессрочно
};

Override apply_command(const Override& cur, const ControlCommand& cmd, uint32_t now_ms);
void apply_override(Config& eff, const Override& ov);

} // namespace heat