#include "bfbc2_gamepad_menu.h"

#include <cstdint>
#include <cstdio>

namespace {

int g_failures = 0;

void Expect(bool condition, const char* description) {
  if (!condition) {
    std::fprintf(stderr, "FAILED: %s\n", description);
    ++g_failures;
  }
}

constexpr uint16_t kA = rex::input::X_INPUT_GAMEPAD_A;
constexpr uint16_t kStart = rex::input::X_INPUT_GAMEPAD_START;
constexpr uint16_t kUp = rex::input::X_INPUT_GAMEPAD_DPAD_UP;
constexpr uint16_t kLeft = rex::input::X_INPUT_GAMEPAD_DPAD_LEFT;

void TestFreshButtons() {
  bfbc2::FreshButtons buttons;
  buttons.Update(kStart);
  Expect(!buttons.Pressed(kStart) && !buttons.Held(kStart),
         "a button from before the menu opened is ignored");
  buttons.Update(kStart | kA);
  Expect(buttons.Pressed(kA) && buttons.Held(kA) && !buttons.Held(kStart),
         "another button works while the old one is still down");
  buttons.Update(kStart | kA);
  Expect(!buttons.Pressed(kA) && buttons.Held(kA), "a held button is pressed only once");
  buttons.Update(0);
  Expect(!buttons.Held(kA), "a released button is up");
  buttons.Update(kStart);
  Expect(buttons.Pressed(kStart), "the old button works after its release");

  buttons.Reset();
  buttons.Update(kStart);
  Expect(!buttons.Pressed(kStart), "a reset ignores held buttons again");
}

void TestStick() {
  rex::input::X_INPUT_GAMEPAD gamepad{};
  gamepad.buttons = kA;
  gamepad.thumb_lx = -32768;
  gamepad.thumb_ly = 32767;
  Expect(bfbc2::MenuButtons(gamepad) == (kA | kLeft | kUp), "the left stick is a D-pad");
  gamepad.thumb_lx = 7000;
  gamepad.thumb_ly = -7000;
  Expect(bfbc2::MenuButtons(gamepad) == kA, "a stick near its center does nothing");
}

}  // namespace

int main() {
  TestFreshButtons();
  TestStick();
  if (g_failures == 0) {
    std::puts("bfbc2_gamepad_menu_test passed");
  }
  return g_failures == 0 ? 0 : 1;
}
