// BFBC2 Recomp on the official ReXGlue SDK.
//
// Hooks for Game.xex, built into its module. They start a level without the
// menu (bfbc2.level), skip its opening scene (bfbc2.skip_intro) and press
// buttons for tests (bfbc2.test_input).

#include "generated/game/bfbc2_recomp_funcs.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <rex/kernel/guest_memory.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>
#include <rex/settings_registry.h>

#include "bfbc2_intro_skip.h"

namespace {

using bfbc2::IntroSkipGate;
using Clock = std::chrono::steady_clock;

std::string SettingText(std::string_view name) {
  auto setting = REX_SETTINGS().Find(name);
  return setting ? (*setting)->GetText() : std::string();
}

// Calls a guest function and leaves the registers as they were.
void CallGuest(PPCContext& ctx, uint8_t* base, PPCFunc* function, uint32_t r3, uint32_t r4 = 0,
               uint32_t r5 = 0) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = r3;
  ctx.r4.u64 = r4;
  ctx.r5.u64 = r5;
  function(ctx, base);
  ctx = saved;
}

// The menu creates the storage manager and selects the player that saves
// belong to. A level start skips the menu, so it has to do both; the game
// writes no checkpoints otherwise.
void SelectStorageUser(PPCContext& ctx, uint8_t* base, uint32_t frontend) {
  constexpr uint32_t kManagerPointer = 0x83CF1738;
  constexpr uint32_t kManagerVtable = 0x82AF36F0;
  constexpr uint32_t kSetActiveUserSlot = 4;
  if (!REX_LOAD_U32(kManagerPointer)) {
    CallGuest(ctx, base, sub_82F0D120, frontend);  // UIMemCard setup
  }
  const uint32_t manager = REX_LOAD_U32(kManagerPointer);
  if (!manager || REX_LOAD_U32(manager) != kManagerVtable) {
    REXLOG_ERROR("Checkpoints will not be saved: the game has no storage manager");
    return;
  }
  auto set_active_user =
      REX_RUNTIME()->FindFunction(REX_LOAD_U32(kManagerVtable + kSetActiveUserSlot * 4));
  if (!set_active_user) {
    REXLOG_ERROR("Checkpoints will not be saved: {}", set_active_user.error().message);
    return;
  }
  CallGuest(ctx, base, *set_active_user, manager, 0);
}

std::mutex g_intro_mutex;
IntroSkipGate g_intro_gate;  // Guarded by g_intro_mutex.

std::string SceneName(uint8_t* base, uint32_t asset) {
  if (!asset) {
    return {};
  }
  const uint32_t begin = REX_LOAD_U32(asset + 12);
  const uint32_t end = REX_LOAD_U32(asset + 16);
  if (!begin || end < begin || end - begin > 128) {
    return {};
  }
  std::string name;
  for (uint32_t address = begin; address < end; ++address) {
    name += static_cast<char>(REX_LOAD_U8(address));
  }
  return name;
}

constexpr uint16_t kBackButton = 0x0020;

struct TestInput {
  uint16_t buttons = 0;
  int16_t left_stick_y = 0;

  bool operator==(const TestInput&) const = default;
};

// What bfbc2.test_input holds down at this time.
TestInput GetTestInput() {
  struct Press {
    std::string_view name;
    TestInput input;
    std::chrono::milliseconds hold{200};
    std::chrono::seconds start{};
  };
  // The menu needs a moment to follow the stick.
  constexpr std::chrono::milliseconds kStickHold{1000};
  static constexpr Press kPresses[] = {
      {"up", {0x0001}},    {"down", {0x0002}},      {"left", {0x0004}}, {"right", {0x0008}},
      {"start", {0x0010}}, {"back", {kBackButton}}, {"a", {0x1000}},    {"b", {0x2000}},
      {"x", {0x4000}},     {"y", {0x8000}},         {"stick_up", {0, INT16_MAX}, kStickHold},
      {"stick_down", {0, INT16_MIN}, kStickHold},
  };
  static const std::vector<Press> presses = [] {
    std::vector<Press> result;
    std::istringstream text(SettingText("bfbc2.test_input"));
    int seconds = 0;
    char separator = 0;
    std::string name;
    while (text >> seconds >> separator && std::getline(text, name, ',')) {
      for (Press press : kPresses) {
        if (name == press.name) {
          press.start = std::chrono::seconds(seconds);
          result.push_back(press);
        }
      }
    }
    return result;
  }();
  static const Clock::time_point start = Clock::now();
  const auto elapsed = Clock::now() - start;
  for (const Press& press : presses) {
    if (elapsed >= press.start && elapsed < press.start + press.hold) {
      return press.input;
    }
  }
  return {};
}

}  // namespace

// The update of the menu, once per frame.
REX_EXTERN(__imp__sub_82F211B8);
REX_HOOK_RAW(sub_82F211B8) {
  // The game needs this long after its first update until it can load a level.
  constexpr auto kStartDelay = std::chrono::seconds(4);
  static const std::string level = SettingText("bfbc2.level");
  static const Clock::time_point first_update = Clock::now();
  static bool started = false;

  const uint32_t frontend = ctx.r3.u32;
  __imp__sub_82F211B8(ctx, base);
  if (level.empty() || started || Clock::now() - first_update < kStartDelay) {
    return;
  }
  started = true;
  if (SettingText("bfbc2.skip_intro") == "true") {
    std::lock_guard lock(g_intro_mutex);
    if (!g_intro_gate.Arm(level, Clock::now())) {
      REXLOG_WARN("The opening scene of {} cannot be skipped automatically", level);
    }
  }
  SelectStorageUser(ctx, base, frontend);
  // The game's own "start single-player". XenonGameSettings.cfg has the level.
  CallGuest(ctx, base, sub_82DCBA60, 0, 1, 0);
  REXLOG_INFO("Started {} without the menu", level);
}

// The input of a scene. Tells when the opening scene runs and can be skipped.
REX_EXTERN(__imp__sub_82EBDDF8);
REX_HOOK_RAW(sub_82EBDDF8) {
  constexpr uint32_t kClientCutsceneVtable = 0x82A2BCC8;
  const uint32_t object = ctx.r3.u32 >= 220 ? ctx.r3.u32 - 220 : 0;
  const bool is_skip_input = object && ctx.r4.u32 == 31 && ctx.r5.u32 == 45 &&
                             REX_LOAD_U32(object) == kClientCutsceneVtable;
  if (!is_skip_input) {
    __imp__sub_82EBDDF8(ctx, base);
    return;
  }
  const uint32_t skip_state = REX_LOAD_U32(object + 256);
  {
    std::lock_guard lock(g_intro_mutex);
    if (g_intro_gate.phase() == IntroSkipGate::Phase::kWaiting) {
      const uint32_t data = REX_LOAD_U32(object + 12);
      const std::string name = SceneName(base, REX_LOAD_U32(object + 64));
      if (g_intro_gate.TryQueue(object, name, data && REX_LOAD_U8(data + 205) != 0,
                                REX_LOAD_U8(object + 260) != 0, REX_LOAD_U32(object + 68),
                                skip_state, Clock::now())) {
        REXLOG_INFO("Pressing Back to skip '{}'", name);
      }
    }
  }
  __imp__sub_82EBDDF8(ctx, base);
  std::lock_guard lock(g_intro_mutex);
  if (g_intro_gate.Confirm(object, skip_state, REX_LOAD_U32(object + 256))) {
    REXLOG_INFO("Skipped the opening scene");
  }
}

// XInputGetState. Presses buttons for the first player: Back until the opening
// scene ends, and those of a test.
REX_EXTERN(__imp__sub_82FA9F08);
REX_HOOK_RAW(sub_82FA9F08) {
  const uint32_t user = ctx.r3.u32;
  const uint32_t state = ctx.r4.u32;
  __imp__sub_82FA9F08(ctx, base);
  if (user != 0 || !state || ctx.r3.u32 != 0) {
    return;
  }
  TestInput input = GetTestInput();
  std::lock_guard lock(g_intro_mutex);
  if (g_intro_gate.Expire(Clock::now()) != IntroSkipGate::Timeout::kNone) {
    REXLOG_WARN("The opening scene was not skipped");
  }
  if (g_intro_gate.phase() == IntroSkipGate::Phase::kInputQueued) {
    input.buttons |= kBackButton;
  }
  // The game ignores a state that has the packet number of the last one.
  static TestInput last_input;
  static uint32_t extra_packets = 0;
  if (input != last_input) {
    last_input = input;
    ++extra_packets;
  }
  REX_STORE_U32(state, REX_LOAD_U32(state) + extra_packets);
  REX_STORE_U16(state + 4, REX_LOAD_U16(state + 4) | input.buttons);
  if (input.left_stick_y) {
    REX_STORE_U16(state + 10, static_cast<uint16_t>(input.left_stick_y));
  }
}
