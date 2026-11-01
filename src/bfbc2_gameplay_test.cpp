#include "bfbc2_gameplay_test.h"

#include <chrono>
#include <thread>
#include <utility>

#include <rex/cvar.h>
#include <rex/memory.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/xthread.h>

#include "generated/default/bfbc2_recomp_init.h"

REXCVAR_DEFINE_BOOL(auto_start_campaign, false, "BFBC2/Debug",
                    "Start the first single-player level after Game initializes");
REXCVAR_DEFINE_INT32(auto_start_campaign_hold_ms, 0, "BFBC2/Debug",
                     "Debug hold on the guest main thread before starting the campaign")
    .range(0, 60000);

namespace bfbc2 {
namespace {

constexpr uint32_t kGameUiSingletonAddress = 0x83CA2298;
constexpr uint32_t kStartLoadingSingleplayerAddress = 0x82DCBA60;

void CallPendingGameTarget(PPCContext& ctx, uint8_t* base, uint32_t address) {
  PPCFunc* target = rex::Runtime::instance()->function_dispatcher()->GetFunction(address);
  if (!target) {
    REX_FATAL("Missing generated Game target 0x{:08X}", address);
    return;
  }
  target(ctx, base);
}

void PendingGameFunction82EB0558(PPCContext& ctx, uint8_t*) {
  ctx.r11.s64 = -2083520512;
  ctx.r3.s64 = ctx.r11.s64 - 0x7870;
}

void PendingGameFunction82EB0AC8(PPCContext& ctx, uint8_t*) {
  ctx.r11.s64 = -2103246848;
  ctx.r3.s64 = ctx.r11.s64 - 0x5C00;
}

void PendingGameFunction82E02108(PPCContext& ctx, uint8_t*) {
  ctx.r3.s64 = 0x24;
}

void PendingGameFunction82EAFC18(PPCContext& ctx, uint8_t* base) {
  ctx.r3.u64 = REX_LOAD_U32(ctx.r3.u32 + 0x198);
  CallPendingGameTarget(ctx, base, 0x82CC94C8);
}

void PendingGameFunction82C6F590(PPCContext& ctx, uint8_t* base) {
  ctx.r3.s64 -= 0xA0;
  CallPendingGameTarget(ctx, base, 0x82C6F2D8);
}

// 0x82EB2928: vtable thunk, tail-calls slot 6 (+0x18) of the object at this+4+288.
void PendingGameFunction82EB2928(PPCContext& ctx, uint8_t* base) {
  ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32 + 4);
  ctx.r3.s64 = ctx.r11.s64 + 288;
  ctx.r11.u64 = REX_LOAD_U32(ctx.r11.u32 + 288);
  ctx.r10.u64 = REX_LOAD_U32(ctx.r11.u32 + 24);
  ctx.ctr.u64 = ctx.r10.u64;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// 0x82EB2940: vtable thunk, selects the object at +544 or +548 of this->4
// depending on bit 7 of the byte at +276, then tail-calls slot 7 (+0x1C).
void PendingGameFunction82EB2940(PPCContext& ctx, uint8_t* base) {
  ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32 + 4);
  ctx.r10.u64 = REX_LOAD_U8(ctx.r11.u32 + 276);
  ctx.r9.u64 = ctx.r10.u32 & 0xFFFFFF80;
  if (ctx.r9.u32 != 0) {
    ctx.r3.u64 = REX_LOAD_U32(ctx.r11.u32 + 544);
  } else {
    ctx.r3.u64 = REX_LOAD_U32(ctx.r11.u32 + 548);
  }
  ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32 + 0);
  ctx.r10.u64 = REX_LOAD_U32(ctx.r11.u32 + 28);
  ctx.ctr.u64 = ctx.r10.u64;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// 0x83053CC8: argument-shifting thunk, tail-branches to 0x834ECFE0.
void PendingGameFunction83053CC8(PPCContext& ctx, uint8_t* base) {
  ctx.r11.u64 = ctx.r3.u64;
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = ctx.r5.u64;
  ctx.r5.s64 = ctx.r11.s64 + 16;
  CallPendingGameTarget(ctx, base, 0x834ECFE0);
}

// 0x83053CE0: argument-shifting thunk, tail-branches to 0x834ED090.
void PendingGameFunction83053CE0(PPCContext& ctx, uint8_t* base) {
  ctx.r11.u64 = ctx.r3.u64;
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.s64 = ctx.r11.s64 + 16;
  CallPendingGameTarget(ctx, base, 0x834ED090);
}

struct PendingGameFunction {
  uint32_t address;
  PPCFunc* function;
};

constexpr PendingGameFunction kPendingGameFunctions[] = {
    {0x82C6F590, &PendingGameFunction82C6F590}, {0x82E02108, &PendingGameFunction82E02108},
    {0x82EAFC18, &PendingGameFunction82EAFC18}, {0x82EB0558, &PendingGameFunction82EB0558},
    {0x82EB0AC8, &PendingGameFunction82EB0AC8}, {0x82EB2928, &PendingGameFunction82EB2928},
    {0x82EB2940, &PendingGameFunction82EB2940}, {0x83053CC8, &PendingGameFunction83053CC8},
    {0x83053CE0, &PendingGameFunction83053CE0},
};

}  // namespace

GameplayTest::~GameplayTest() {
  Shutdown();
}

void GameplayTest::Start(rex::Runtime* runtime, rex::system::XThread* thread) {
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
  monitor_thread_ = std::thread([this, runtime, thread = std::move(main_thread)]() {
    auto wait_or_stop = [this](std::chrono::milliseconds duration) {
      std::unique_lock lock(monitor_mutex_);
      return monitor_condition_.wait_for(lock, duration,
                                         [this]() { return stop_requested_.load(); });
    };

    auto* dispatcher = runtime->function_dispatcher();
    while (!stop_requested_.load()) {
      if (dispatcher->GetFunction(kStartLoadingSingleplayerAddress)) {
        for (const PendingGameFunction& mapping : kPendingGameFunctions) {
          if (!dispatcher->GetFunction(mapping.address) &&
              !dispatcher->SetFunction(mapping.address, mapping.function)) {
            REXLOG_ERROR("--auto_start_campaign could not register pending Game function 0x{:08X}",
                         mapping.address);
            return;
          }
        }

        const auto* ui_singleton =
            runtime->memory()->TranslateVirtual<rex::be<uint32_t>*>(kGameUiSingletonAddress);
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

    const auto* ui_singleton =
        runtime->memory()->TranslateVirtual<rex::be<uint32_t>*>(kGameUiSingletonAddress);
    if (!dispatcher->GetFunction(kStartLoadingSingleplayerAddress) ||
        static_cast<uint32_t>(*ui_singleton) == 0) {
      REXLOG_ERROR(
          "--auto_start_campaign could not find the initialized Game "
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

      const auto hold_ms = REXCVAR_GET(auto_start_campaign_hold_ms);
      if (hold_ms > 0) {
        REXLOG_INFO("--auto_start_campaign holding the guest main thread for {} ms", hold_ms);
        std::this_thread::sleep_for(std::chrono::milliseconds(hold_ms));
      }

      uint64_t arguments[] = {0, 1, 0};
      auto* current_thread = rex::system::XThread::GetCurrentThread();
      dispatcher->Execute(current_thread->thread_state(), kStartLoadingSingleplayerAddress,
                          arguments, 3);
      REXLOG_INFO(
          "--auto_start_campaign executed the stock single-player "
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

}  // namespace bfbc2
