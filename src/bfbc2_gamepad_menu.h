#pragma once

#include <cstdint>
#include <functional>

#include <rex/input/input.h>

namespace bfbc2 {

// Reads all controllers as one, also while the game is not allowed to see
// them. False without a controller.
using PollGamepad = std::function<bool(rex::input::X_INPUT_GAMEPAD*)>;

// The buttons for a menu, with the left stick as a second D-pad.
inline uint16_t MenuButtons(const rex::input::X_INPUT_GAMEPAD& gamepad) {
  constexpr int kStickThreshold = 16000;
  const int x = static_cast<int16_t>(gamepad.thumb_lx);
  const int y = static_cast<int16_t>(gamepad.thumb_ly);
  uint16_t buttons = static_cast<uint16_t>(gamepad.buttons);
  if (x < -kStickThreshold) {
    buttons |= rex::input::X_INPUT_GAMEPAD_DPAD_LEFT;
  } else if (x > kStickThreshold) {
    buttons |= rex::input::X_INPUT_GAMEPAD_DPAD_RIGHT;
  }
  if (y > kStickThreshold) {
    buttons |= rex::input::X_INPUT_GAMEPAD_DPAD_UP;
  } else if (y < -kStickThreshold) {
    buttons |= rex::input::X_INPUT_GAMEPAD_DPAD_DOWN;
  }
  return buttons;
}

// Leaves out buttons that were down already when the menu opened, until they
// are released. Otherwise the buttons that open a menu would also act in it.
class FreshButtons {
 public:
  void Reset() { *this = {}; }

  // Takes the buttons that are down now.
  void Update(uint16_t buttons) {
    stale_ &= buttons;
    const uint16_t fresh = buttons & ~stale_;
    pressed_ = fresh & ~held_;
    held_ = fresh;
  }

  bool Held(uint16_t button) const { return (held_ & button) != 0; }
  // Whether the button went down with the last update.
  bool Pressed(uint16_t button) const { return (pressed_ & button) != 0; }

 private:
  uint16_t stale_ = 0xFFFF;
  uint16_t held_ = 0;
  uint16_t pressed_ = 0;
};

}  // namespace bfbc2
