#include "bfbc2_gameplay_test.h"

#include <chrono>
#include <utility>

#include <rex/cvar.h>
#include <rex/memory.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/xthread.h>

#include "generated/default/bfbc2_recomp_init.h"

REXCVAR_DEFINE_BOOL(
    auto_start_campaign, false, "BFBC2/Debug",
    "Start the first single-player level after Game initializes");

namespace bfbc2 {
namespace {

constexpr uint32_t kGameUiSingletonAddress = 0x83CA2298;
constexpr uint32_t kStartLoadingSingleplayerAddress = 0x82DCBA60;

template <uint32_t Target>
void PendingGameAdjustor(PPCContext &ctx, uint8_t *base) {
  ctx.r3.s64 -= 0x38;
  auto *target =
      rex::Runtime::instance()->function_dispatcher()->GetFunction(Target);
  REX_FATAL_IF(target, "Missing Game adjustor target 0x{:08X}", Target);
  target(ctx, base);
}

void PendingGameFunction832DE578(PPCContext &ctx, uint8_t *base) {
  const uint32_t value = REX_LOAD_U32(ctx.r3.u32 + 0x5C);
  ctx.r3.u64 = value ? REX_LOAD_U16(value + 0x96) : 0;
}

struct PendingGameFunction {
  uint32_t address;
  PPCFunc *function;
};

constexpr PendingGameFunction kPendingGameFunctions[] = {
    {0x82B8E020, &PendingGameAdjustor<0x82B82D40>},
    {0x82B8E030, &PendingGameAdjustor<0x82B82E58>},
    {0x82B8E038, &PendingGameAdjustor<0x82B82D48>},
    {0x82B8E040, &PendingGameAdjustor<0x82B82E00>},
    {0x82B8E048, &PendingGameAdjustor<0x82B82E10>},
    {0x82B8E050, &PendingGameAdjustor<0x82B82EB8>},
    {0x82B8E060, &PendingGameAdjustor<0x82B82EE0>},
    {0x82B8E068, &PendingGameAdjustor<0x82B82ED0>},
    {0x82B8E078, &PendingGameAdjustor<0x82B8DFF8>},
    {0x82B8E080, &PendingGameAdjustor<0x82B82E90>},
    {0x82B8E088, &PendingGameAdjustor<0x82B82D20>},
    {0x82B8E090, &PendingGameAdjustor<0x82B82D60>},
    {0x82B8E098, &PendingGameAdjustor<0x82CC41F8>},
    {0x82B8E0B0, &PendingGameAdjustor<0x82B8E008>},
    {0x832DE578, &PendingGameFunction832DE578},
};

} // namespace

GameplayTest::~GameplayTest() { Shutdown(); }

void GameplayTest::Start(rex::Runtime *runtime, rex::system::XThread *thread) {
  if (!REXCVAR_GET(auto_start_campaign)) {
    return;
  }
  if (!runtime || !thread) {
    REXLOG_ERROR(
        "--auto_start_campaign cannot start without a runtime and main "
        "guest thread");
    return;
  }

  bool expected = false;
  if (!started_.compare_exchange_strong(expected, true)) {
    return;
  }

  stop_requested_.store(false);
  auto main_thread = rex::system::retain_object(thread);
  monitor_thread_ = std::thread([this, runtime,
                                 thread = std::move(main_thread)]() {
    auto wait_or_stop = [this](std::chrono::milliseconds duration) {
      std::unique_lock lock(monitor_mutex_);
      return monitor_condition_.wait_for(
          lock, duration, [this]() { return stop_requested_.load(); });
    };

    auto *dispatcher = runtime->function_dispatcher();
    while (!stop_requested_.load()) {
      if (dispatcher->GetFunction(kStartLoadingSingleplayerAddress)) {
        for (const auto &mapping : kPendingGameFunctions) {
          if (!dispatcher->GetFunction(mapping.address) &&
              !dispatcher->SetFunction(mapping.address, mapping.function)) {
            REXLOG_ERROR(
                "--auto_start_campaign could not register pending Game "
                "function 0x{:08X}",
                mapping.address);
            return;
          }
        }

        const auto *ui_singleton =
            runtime->memory()->TranslateVirtual<rex::be<uint32_t> *>(
                kGameUiSingletonAddress);
        if (static_cast<uint32_t>(*ui_singleton) != 0) {
          break;
        }
      }

      if (wait_or_stop(std::chrono::milliseconds(50))) {
        return;
      }
    }

    if (wait_or_stop(std::chrono::seconds(4))) {
      return;
    }

    const auto *ui_singleton =
        runtime->memory()->TranslateVirtual<rex::be<uint32_t> *>(
            kGameUiSingletonAddress);
    if (!dispatcher->GetFunction(kStartLoadingSingleplayerAddress) ||
        static_cast<uint32_t>(*ui_singleton) == 0) {
      REXLOG_ERROR("--auto_start_campaign could not find the initialized Game "
                   "frontend");
      return;
    }

    thread->EnqueueGuestThreadCallback([dispatcher]() {
      if (!dispatcher->GetFunction(kStartLoadingSingleplayerAddress)) {
        REXLOG_ERROR(
            "--auto_start_campaign lost the Game single-player startup "
            "function");
        return;
      }

      uint64_t arguments[] = {0, 1, 0};
      auto *current_thread = rex::system::XThread::GetCurrentThread();
      dispatcher->Execute(current_thread->thread_state(),
                          kStartLoadingSingleplayerAddress, arguments, 3);
      REXLOG_INFO("--auto_start_campaign executed the stock single-player "
                  "startup path");
    });
    REXLOG_INFO(
        "--auto_start_campaign scheduled the stock single-player startup "
        "path");
  });
}

void GameplayTest::Shutdown() {
  stop_requested_.store(true);
  monitor_condition_.notify_all();
  if (monitor_thread_.joinable()) {
    monitor_thread_.join();
  }
}

} // namespace bfbc2
