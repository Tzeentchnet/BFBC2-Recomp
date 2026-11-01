#include <rex/input/input.h>
#include <rex/kernel/xam/input_injection.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <thread>

namespace {

bool Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                             \
  do {                                                \
    if (!Check((expression), #expression, __LINE__)) \
      return 1;                                       \
  } while (false)

bool Guard(void* context) noexcept {
  return static_cast<std::atomic<bool>*>(context)->load();
}

}  // namespace

int main() {
  using namespace rex::input;
  using namespace rex::kernel::xam;

  ClearSyntheticInput();
  std::atomic<bool> valid{true};
  const SyntheticInputStep steps[] = {
      {0, 1}, {X_INPUT_GAMEPAD_BACK, 2, 128, 64}, {0, 1}};

  CHECK(!TryQueueOwnedSyntheticInputSequence(nullptr, 1, 0, &Guard, &valid));
  CHECK(!TryQueueOwnedSyntheticInputSequence(steps, 0, 0, &Guard, &valid));
  CHECK(!TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 4, &Guard, &valid));
  CHECK(!TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, nullptr, &valid));
  const SyntheticInputStep zero_step[] = {{X_INPUT_GAMEPAD_BACK, 0}};
  CHECK(!TryQueueOwnedSyntheticInputSequence(zero_step, 1, 0, &Guard, &valid));
  const std::array<SyntheticInputStep, 17> too_many{};
  CHECK(!TryQueueOwnedSyntheticInputSequence(too_many.data(), too_many.size(), 0, &Guard, &valid));

  const auto token =
      TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, &Guard, &valid);
  CHECK(token != 0);
  CHECK(!TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, &Guard, &valid));
  CHECK(!CancelOwnedSyntheticInputSequence(token + 1));

  X_INPUT_STATE state{};
  state.gamepad.buttons = X_INPUT_GAMEPAD_A;
  state.packet_number = 10;
  ApplySyntheticInputForUser(&state, 1);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == X_INPUT_GAMEPAD_A);
  CHECK(static_cast<uint32_t>(state.packet_number) == 10);
  ApplySyntheticInputForUser(&state, 0);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == X_INPUT_GAMEPAD_A);
  CHECK(static_cast<uint32_t>(state.packet_number) == 10);

  state.gamepad.left_trigger = 20;
  state.gamepad.right_trigger = 100;
  ApplySyntheticInputForUser(&state, 0);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) ==
        (X_INPUT_GAMEPAD_A | X_INPUT_GAMEPAD_BACK));
  CHECK(state.gamepad.left_trigger == 128);
  CHECK(state.gamepad.right_trigger == 100);
  CHECK(static_cast<uint32_t>(state.packet_number) == 11);
  state = {};
  ApplySyntheticInputForUser(&state, 0);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == X_INPUT_GAMEPAD_BACK);
  state = {};
  ApplySyntheticInputForUser(&state, 0);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == 0);
  CHECK(!CancelOwnedSyntheticInputSequence(token));

  const auto guarded =
      TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, &Guard, &valid);
  CHECK(guarded != 0 && guarded != token);
  CHECK(!CancelOwnedSyntheticInputSequence(token));
  state = {};
  ApplySyntheticInputForUser(&state, 0);
  valid.store(false);
  state = {};
  ApplySyntheticInputForUser(&state, 0);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == 0);
  CHECK(!CancelOwnedSyntheticInputSequence(guarded));
  valid.store(true);
  state = {};
  ApplySyntheticInputForUser(&state, 0);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == 0);

  const auto replaced =
      TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, &Guard, &valid);
  CHECK(replaced != 0);
  QueueSyntheticInput(X_INPUT_GAMEPAD_A, 1);
  CHECK(!CancelOwnedSyntheticInputSequence(replaced));
  CHECK(!TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, &Guard, &valid));
  state = {};
  ApplySyntheticInputForUser(&state, 3);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == X_INPUT_GAMEPAD_A);

  SetSyntheticAutoTap(X_INPUT_GAMEPAD_A, true);
  CHECK(!TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, &Guard, &valid));
  CHECK(!CancelOwnedSyntheticInputSequence(replaced));
  state = {};
  ApplySyntheticInputForUser(&state, 0);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == X_INPUT_GAMEPAD_A);
  ClearSyntheticInput();

  const auto with_auto_tap =
      TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, &Guard, &valid);
  CHECK(with_auto_tap != 0);
  SetSyntheticAutoTap(X_INPUT_GAMEPAD_A, true);
  CHECK(CancelOwnedSyntheticInputSequence(with_auto_tap));
  state = {};
  ApplySyntheticInputForUser(&state, 0);
  CHECK(static_cast<uint16_t>(state.gamepad.buttons) == X_INPUT_GAMEPAD_A);
  ClearSyntheticInput();

  std::atomic<bool> start{false};
  std::array<SyntheticInputToken, 2> concurrent{};
  auto enqueue = [&](size_t index) {
    while (!start.load()) {
      std::this_thread::yield();
    }
    concurrent[index] =
        TryQueueOwnedSyntheticInputSequence(steps, std::size(steps), 0, &Guard, &valid);
  };
  std::thread first(enqueue, 0);
  std::thread second(enqueue, 1);
  start.store(true);
  first.join();
  second.join();
  CHECK((concurrent[0] != 0) != (concurrent[1] != 0));
  CHECK(CancelOwnedSyntheticInputSequence(concurrent[0] ? concurrent[0] : concurrent[1]));
  ClearSyntheticInput();
  return 0;
}
