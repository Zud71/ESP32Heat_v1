#include "override.h"

namespace heat {

bool command_allowed(const Override& cur, const ControlCommand& cmd, uint32_t now_ms) {
  if (cmd.type == CmdType::NONE) return false;
  if (!cur.active || cur.expired(now_ms)) return true;

  // Возобновление после STOP — осознанное локальное действие.
  // LOCAL (и выше) снимает STOP; HA и SMS не могут.
  if (cmd.type == CmdType::CLEAR &&
      cur.priority == (uint8_t)CmdSource::STOP &&
      cmd.priority <= (uint8_t)CmdSource::LOCAL) {
    return true;
  }

  return cmd.priority <= cur.priority;
}

Override apply_command(const Override& cur, const ControlCommand& cmd, uint32_t now_ms) {
  if (!command_allowed(cur, cmd, now_ms)) return cur;

  switch (cmd.type) {
    case CmdType::SET: {
      // SET дополняет активный оверрайд: смена температуры не сбрасывает режим.
      Override o = (cur.active && !cur.expired(now_ms)) ? cur : Override{};
      o.active = true;
      o.priority = cmd.priority;
      o.expires_ms = cmd.ttl_ms ? (now_ms + cmd.ttl_ms) : 0;
      if (cmd.ov.has_mode)    { o.has_mode = true;    o.mode = cmd.ov.mode; }
      if (cmd.ov.has_room_sp) { o.has_room_sp = true; o.room_sp = cmd.ov.room_sp; }
      if (cmd.ov.has_cool_sp) { o.has_cool_sp = true; o.cool_sp = cmd.ov.cool_sp; }
      return o;
    }
    case CmdType::STOP: {
      Override o;
      o.active = true;
      o.priority = (uint8_t)CmdSource::STOP;
      o.expires_ms = cmd.ttl_ms ? (now_ms + cmd.ttl_ms) : 0;
      o.has_mode = true;
      o.mode = Mode::OFF;
      return o;
    }
    case CmdType::CLEAR:
      return Override{};
    case CmdType::NONE:
    default:
      return cur;
  }
}

void apply_override(Config& eff, const Override& ov) {
  if (!ov.active) return;
  if (ov.has_mode)    eff.mode = ov.mode;
  if (ov.has_room_sp) eff.room_sp = ov.room_sp;
  if (ov.has_cool_sp) eff.cool_sp = ov.cool_sp;
}

} // namespace heat