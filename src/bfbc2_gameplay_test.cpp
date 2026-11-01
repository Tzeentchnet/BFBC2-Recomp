#include "bfbc2_gameplay_test.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <string>
#include <map>
#include <thread>
#include <vector>
#include <utility>

#include <rex/cvar.h>
#include <rex/memory.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/kernel_state.h>
#include <rex/system/util/object_table.h>
#include <rex/system/xthread.h>

#include "generated/default/bfbc2_recomp_init.h"

REXCVAR_DECLARE(std::string, campaign_level);
REXCVAR_DEFINE_BOOL(auto_start_campaign, false, "BFBC2/Debug",
                    "Start the first single-player level after Game initializes");
REXCVAR_DEFINE_BOOL(guest_sampler, false, "BFBC2/Debug",
                    "Sample guest thread call stacks and log hot spots every window");
REXCVAR_DEFINE_INT32(guest_sampler_window_seconds, 10, "BFBC2/Debug",
                     "Seconds per --guest_sampler reporting window")
    .range(1, 120);
REXCVAR_DEFINE_INT32(auto_start_campaign_hold_ms, 0, "BFBC2/Debug",
                     "Debug hold on the guest main thread before starting the campaign")
    .range(0, 60000);
REXCVAR_DEFINE_BOOL(friendly_order_trace, false, "BFBC2/Debug",
                    "Trace friendly squad order selection and movement execution");

namespace bfbc2 {
namespace {

constexpr uint32_t kGameUiSingletonAddress = 0x83CA2298;
constexpr uint32_t kCampaignLevelStringAddress = 0x82A1D66C;
constexpr char kDefaultCampaignLevel[] = "Levels/SP_01";
constexpr uint32_t kFriendlyOrderUpdate192Address = 0x832278D0;
constexpr uint32_t kFriendlyOrderUpdate168Address = 0x8322A000;
constexpr uint32_t kFollowPlayerExecutorAddress = 0x832089D0;
constexpr uint32_t kMovementOrderExecutorAddress = 0x83208730;
constexpr uint32_t kMoveInFormationCreatorAddress = 0x83229B08;
constexpr uint32_t kSquadBehaviourMemberUpdateAddress = 0x832172B8;
constexpr uint32_t kOrderRandomWalkVtable = 0x82A8740C;
constexpr uint32_t kOrderPatrolVtable = 0x82A87438;
constexpr uint32_t kOrderMoveToVtable = 0x82A87464;
constexpr uint32_t kMoveInFormationVtable = 0x82A88C24;

PPCFunc* g_friendly_order_update_192 = nullptr;
PPCFunc* g_friendly_order_update_168 = nullptr;
PPCFunc* g_follow_player_executor = nullptr;
PPCFunc* g_movement_order_executor = nullptr;
PPCFunc* g_move_in_formation_creator = nullptr;
PPCFunc* g_squad_behaviour_member_update = nullptr;
std::mutex g_friendly_order_trace_mutex;
std::map<uint64_t, uint32_t> g_friendly_order_manager_counts;
std::map<uint32_t, uint32_t> g_friendly_order_modes;

struct FollowPlayerExecutorTrace {
  uint64_t calls = 0;
  uint32_t receiver = 0;
  uint32_t target = 0;
  uint8_t owner_flag = 0;
};

std::map<uint32_t, FollowPlayerExecutorTrace> g_follow_player_executors;

struct MovementOrderExecutorTrace {
  uint64_t calls = 0;
  uint32_t receiver = 0;
  uint32_t execution_context = 0;
  std::array<uint32_t, 3> destination{};
};

std::map<uint32_t, MovementOrderExecutorTrace> g_movement_order_executors;
uint64_t g_move_in_formation_creator_calls = 0;

struct MoveInFormationUpdateTrace {
  uint64_t calls = 0;
  uint32_t members = 0;
};

std::map<uint32_t, MoveInFormationUpdateTrace>
    g_move_in_formation_updates;

const char* MovementOrderName(uint32_t vtable) {
  switch (vtable) {
    case kOrderRandomWalkVtable:
      return "OrderRandomWalk";
    case kOrderPatrolVtable:
      return "OrderPatrol";
    case kOrderMoveToVtable:
      return "OrderMoveTo";
    default:
      return "UnknownMovementOrder";
  }
}

void TraceFriendlyOrderManager(PPCContext& ctx, uint8_t* base, PPCFunc* original,
                               uint32_t function_address, uint32_t mode_array_offset) {
  const uint32_t manager = ctx.r3.u32;
  original(ctx, base);

  const uint32_t begin = REX_LOAD_U32(manager + 12);
  const uint32_t end = REX_LOAD_U32(manager + 16);
  const uint32_t mode_array = REX_LOAD_U32(manager + mode_array_offset);
  if (end < begin || ((end - begin) & 3) != 0 || end - begin > 4096) {
    REXLOG_ERROR(
        "[FriendlyOrder] invalid member array function=0x{:08X} manager=0x{:08X} "
        "begin=0x{:08X} end=0x{:08X}",
        function_address, manager, begin, end);
    return;
  }

  const uint32_t count = (end - begin) / 4;
  {
    std::lock_guard lock(g_friendly_order_trace_mutex);
    const uint64_t key = (static_cast<uint64_t>(function_address) << 32) | manager;
    const auto [it, inserted] = g_friendly_order_manager_counts.emplace(key, count);
    if (inserted || it->second != count) {
      REXLOG_INFO(
          "[FriendlyOrder] manager function=0x{:08X} object=0x{:08X} members={} "
          "mode_array=0x{:08X}",
          function_address, manager, count, mode_array);
      it->second = count;
    }
  }

  if (count != 0 && mode_array == 0) {
    REXLOG_ERROR(
        "[FriendlyOrder] null mode array function=0x{:08X} manager=0x{:08X} members={}",
        function_address, manager, count);
    return;
  }

  for (uint32_t entry = begin; entry != end; entry += 4) {
    const uint32_t member = REX_LOAD_U32(entry);
    if (member == 0) {
      REXLOG_ERROR(
          "[FriendlyOrder] null member function=0x{:08X} manager=0x{:08X} entry=0x{:08X}",
          function_address, manager, entry);
      continue;
    }

    const uint32_t slot = REX_LOAD_U32(member + 20);
    if (slot > 4096 || mode_array > UINT32_MAX - slot * 16) {
      REXLOG_ERROR(
          "[FriendlyOrder] invalid slot function=0x{:08X} manager=0x{:08X} "
          "member=0x{:08X} slot={}",
          function_address, manager, member, slot);
      continue;
    }

    const uint32_t state = mode_array + slot * 16;
    const uint32_t mode = REX_LOAD_U32(state + 8);
    const uint32_t source = REX_LOAD_U32(state);
    const uint32_t resolver_object = source ? REX_LOAD_U32(source + 8) : 0;
    const uint32_t resolver_vtable =
        resolver_object ? REX_LOAD_U32(resolver_object) : 0;
    const uint32_t eligibility_function =
        resolver_vtable ? REX_LOAD_U32(resolver_vtable + 0x1C) : 0;
    const uint32_t target_function =
        resolver_vtable ? REX_LOAD_U32(resolver_vtable + 0x20) : 0;
    const uint32_t linked_target =
        resolver_object ? REX_LOAD_U32(resolver_object + 0x20) : 0;
    const uint32_t linked_target_vtable =
        linked_target ? REX_LOAD_U32(linked_target) : 0;
    const uint32_t linked_target_type_function =
        linked_target_vtable ? REX_LOAD_U32(linked_target_vtable + 8) : 0;
    std::lock_guard lock(g_friendly_order_trace_mutex);
    const auto [it, inserted] = g_friendly_order_modes.emplace(state, mode);
    if (inserted || it->second != mode) {
      const uint32_t previous = inserted ? 0 : it->second;
      REXLOG_INFO(
          "[FriendlyOrder] state=0x{:08X} member=0x{:08X} slot={} mode={}->{} "
          "follow_player={} follow_leader_into_vehicle={} source=0x{:08X} "
          "resolver=0x{:08X} vtable=0x{:08X} eligibility=0x{:08X} "
          "target_getter=0x{:08X} linked_target=0x{:08X} "
          "linked_target_vtable=0x{:08X} linked_target_type=0x{:08X}",
          state, member, slot, previous, mode, mode != 1, mode == 3,
          source, resolver_object, resolver_vtable, eligibility_function,
          target_function, linked_target, linked_target_vtable,
          linked_target_type_function);
      it->second = mode;
    }
    if (mode < 1 || mode > 3) {
      REXLOG_ERROR(
          "[FriendlyOrder] unexpected mode function=0x{:08X} manager=0x{:08X} "
          "state=0x{:08X} mode={}",
          function_address, manager, state, mode);
    }
  }
}

void TraceFriendlyOrderUpdate192(PPCContext& ctx, uint8_t* base) {
  TraceFriendlyOrderManager(ctx, base, g_friendly_order_update_192,
                            kFriendlyOrderUpdate192Address, 192);
}

void TraceFriendlyOrderUpdate168(PPCContext& ctx, uint8_t* base) {
  TraceFriendlyOrderManager(ctx, base, g_friendly_order_update_168,
                            kFriendlyOrderUpdate168Address, 168);
}

void TraceMovementOrderExecutor(PPCContext& ctx, uint8_t* base) {
  const uint32_t order = ctx.r3.u32;
  const uint32_t receiver = ctx.r4.u32;
  const uint32_t execution_context = ctx.r5.u32;
  const uint32_t vtable = REX_LOAD_U32(order);
  const uint32_t behaviour = REX_LOAD_U32(order + 12);
  const uint32_t owner = REX_LOAD_U32(order + 24);
  const std::array<uint32_t, 3> destination = {
      REX_LOAD_U32(order + 48),
      REX_LOAD_U32(order + 52),
      REX_LOAD_U32(order + 56),
  };

  g_movement_order_executor(ctx, base);
  const uint32_t result = ctx.r3.u32;

  uint64_t calls = 0;
  bool should_log = false;
  {
    std::lock_guard lock(g_friendly_order_trace_mutex);
    auto [it, inserted] = g_movement_order_executors.try_emplace(order);
    MovementOrderExecutorTrace& trace = it->second;
    ++trace.calls;
    calls = trace.calls;
    should_log =
        inserted || trace.receiver != receiver ||
        trace.execution_context != execution_context ||
        trace.destination != destination || calls % 300 == 0;
    trace.receiver = receiver;
    trace.execution_context = execution_context;
    trace.destination = destination;
  }

  if (should_log) {
    REXLOG_INFO(
        "[FriendlyOrder] movement executor type={} vtable=0x{:08X} "
        "order=0x{:08X} calls={} receiver=0x{:08X} context=0x{:08X} "
        "behaviour=0x{:08X} owner=0x{:08X} "
        "destination_bits=({:08X},{:08X},{:08X}) result=0x{:08X}",
        MovementOrderName(vtable), vtable, order, calls, receiver,
        execution_context, behaviour, owner, destination[0], destination[1],
        destination[2], result);
  }
}

void TraceMoveInFormationCreator(PPCContext& ctx, uint8_t* base) {
  g_move_in_formation_creator(ctx, base);
  const uint32_t behaviour = ctx.r3.u32;
  const uint32_t vtable = behaviour ? REX_LOAD_U32(behaviour) : 0;

  uint64_t calls = 0;
  {
    std::lock_guard lock(g_friendly_order_trace_mutex);
    calls = ++g_move_in_formation_creator_calls;
  }
  REXLOG_INFO(
      "[FriendlyOrder] SquadBehaviourMoveInFormation creator calls={} "
      "behaviour=0x{:08X} vtable=0x{:08X}",
      calls, behaviour, vtable);
}

void TraceSquadBehaviourMemberUpdate(PPCContext& ctx, uint8_t* base) {
  const uint32_t behaviour = ctx.r3.u32;
  const uint32_t vtable = REX_LOAD_U32(behaviour);
  if (vtable != kMoveInFormationVtable) {
    g_squad_behaviour_member_update(ctx, base);
    return;
  }

  const uint32_t begin = REX_LOAD_U32(behaviour + 12);
  const uint32_t end = REX_LOAD_U32(behaviour + 16);
  const bool valid_members =
      end >= begin && ((end - begin) & 3) == 0 && end - begin <= 4096;
  const uint32_t members = valid_members ? (end - begin) / 4 : 0;

  g_squad_behaviour_member_update(ctx, base);

  uint64_t calls = 0;
  bool should_log = false;
  {
    std::lock_guard lock(g_friendly_order_trace_mutex);
    auto [it, inserted] = g_move_in_formation_updates.try_emplace(behaviour);
    MoveInFormationUpdateTrace& trace = it->second;
    ++trace.calls;
    calls = trace.calls;
    should_log = inserted || trace.members != members || calls % 300 == 0;
    trace.members = members;
  }

  if (!valid_members) {
    REXLOG_ERROR(
        "[FriendlyOrder] invalid MoveInFormation member array "
        "behaviour=0x{:08X} begin=0x{:08X} end=0x{:08X}",
        behaviour, begin, end);
  } else if (should_log) {
    REXLOG_INFO(
        "[FriendlyOrder] MoveInFormation member update behaviour=0x{:08X} "
        "calls={} members={}",
        behaviour, calls, members);
  }
}

void TraceFollowPlayerExecutor(PPCContext& ctx, uint8_t* base) {
  const uint32_t order = ctx.r3.u32;
  const uint32_t receiver = ctx.r4.u32;
  const uint32_t execution_context = ctx.r5.u32;
  const uint32_t behaviour = REX_LOAD_U32(order + 12);
  const uint32_t owner = REX_LOAD_U32(order + 24);
  const uint32_t target = REX_LOAD_U32(order + 48);
  const uint8_t owner_flag = owner ? REX_LOAD_U8(owner + 259) : 0;

  g_follow_player_executor(ctx, base);
  const uint32_t result = ctx.r3.u32;

  uint64_t calls = 0;
  bool should_log = false;
  {
    std::lock_guard lock(g_friendly_order_trace_mutex);
    auto [it, inserted] = g_follow_player_executors.try_emplace(order);
    FollowPlayerExecutorTrace& trace = it->second;
    ++trace.calls;
    calls = trace.calls;
    should_log = inserted || trace.receiver != receiver || trace.target != target ||
                 trace.owner_flag != owner_flag || calls % 300 == 0;
    trace.receiver = receiver;
    trace.target = target;
    trace.owner_flag = owner_flag;
  }

  if (should_log) {
    REXLOG_INFO(
        "[FriendlyOrder] FollowPlayer executor order=0x{:08X} calls={} "
        "receiver=0x{:08X} context=0x{:08X} behaviour=0x{:08X} "
        "owner=0x{:08X} owner_flag={} target=0x{:08X} result=0x{:08X}",
        order, calls, receiver, execution_context, behaviour, owner, owner_flag, target,
        result);
  }
}

bool InstallFriendlyOrderTrace(rex::runtime::FunctionDispatcher* dispatcher) {
  if (g_friendly_order_update_192 && g_friendly_order_update_168 &&
      g_follow_player_executor && g_movement_order_executor &&
      g_move_in_formation_creator && g_squad_behaviour_member_update) {
    return true;
  }

  PPCFunc* update_192 = dispatcher->GetFunction(kFriendlyOrderUpdate192Address);
  PPCFunc* update_168 = dispatcher->GetFunction(kFriendlyOrderUpdate168Address);
  PPCFunc* follow_player_executor =
      dispatcher->GetFunction(kFollowPlayerExecutorAddress);
  PPCFunc* movement_order_executor =
      dispatcher->GetFunction(kMovementOrderExecutorAddress);
  PPCFunc* move_in_formation_creator =
      dispatcher->GetFunction(kMoveInFormationCreatorAddress);
  PPCFunc* squad_behaviour_member_update =
      dispatcher->GetFunction(kSquadBehaviourMemberUpdateAddress);
  if (!update_192 || !update_168 || !follow_player_executor ||
      !movement_order_executor || !move_in_formation_creator ||
      !squad_behaviour_member_update) {
    return false;
  }

  g_friendly_order_update_192 = update_192;
  g_friendly_order_update_168 = update_168;
  g_follow_player_executor = follow_player_executor;
  g_movement_order_executor = movement_order_executor;
  g_move_in_formation_creator = move_in_formation_creator;
  g_squad_behaviour_member_update = squad_behaviour_member_update;
  if (!dispatcher->SetFunction(kFriendlyOrderUpdate192Address,
                               &TraceFriendlyOrderUpdate192)) {
    g_friendly_order_update_192 = nullptr;
    g_friendly_order_update_168 = nullptr;
    g_follow_player_executor = nullptr;
    g_movement_order_executor = nullptr;
    g_move_in_formation_creator = nullptr;
    g_squad_behaviour_member_update = nullptr;
    return false;
  }
  if (!dispatcher->SetFunction(kFriendlyOrderUpdate168Address,
                               &TraceFriendlyOrderUpdate168)) {
    dispatcher->SetFunction(kFriendlyOrderUpdate192Address, update_192);
    g_friendly_order_update_192 = nullptr;
    g_friendly_order_update_168 = nullptr;
    g_follow_player_executor = nullptr;
    g_movement_order_executor = nullptr;
    g_move_in_formation_creator = nullptr;
    g_squad_behaviour_member_update = nullptr;
    return false;
  }
  if (!dispatcher->SetFunction(kFollowPlayerExecutorAddress,
                               &TraceFollowPlayerExecutor)) {
    dispatcher->SetFunction(kFriendlyOrderUpdate168Address, update_168);
    dispatcher->SetFunction(kFriendlyOrderUpdate192Address, update_192);
    g_friendly_order_update_192 = nullptr;
    g_friendly_order_update_168 = nullptr;
    g_follow_player_executor = nullptr;
    g_movement_order_executor = nullptr;
    g_move_in_formation_creator = nullptr;
    g_squad_behaviour_member_update = nullptr;
    return false;
  }
  if (!dispatcher->SetFunction(kMovementOrderExecutorAddress,
                               &TraceMovementOrderExecutor)) {
    dispatcher->SetFunction(kFollowPlayerExecutorAddress,
                            follow_player_executor);
    dispatcher->SetFunction(kFriendlyOrderUpdate168Address, update_168);
    dispatcher->SetFunction(kFriendlyOrderUpdate192Address, update_192);
    g_friendly_order_update_192 = nullptr;
    g_friendly_order_update_168 = nullptr;
    g_follow_player_executor = nullptr;
    g_movement_order_executor = nullptr;
    g_move_in_formation_creator = nullptr;
    g_squad_behaviour_member_update = nullptr;
    return false;
  }
  if (!dispatcher->SetFunction(kMoveInFormationCreatorAddress,
                               &TraceMoveInFormationCreator)) {
    dispatcher->SetFunction(kMovementOrderExecutorAddress,
                            movement_order_executor);
    dispatcher->SetFunction(kFollowPlayerExecutorAddress,
                            follow_player_executor);
    dispatcher->SetFunction(kFriendlyOrderUpdate168Address, update_168);
    dispatcher->SetFunction(kFriendlyOrderUpdate192Address, update_192);
    g_friendly_order_update_192 = nullptr;
    g_friendly_order_update_168 = nullptr;
    g_follow_player_executor = nullptr;
    g_movement_order_executor = nullptr;
    g_move_in_formation_creator = nullptr;
    g_squad_behaviour_member_update = nullptr;
    return false;
  }
  if (!dispatcher->SetFunction(kSquadBehaviourMemberUpdateAddress,
                               &TraceSquadBehaviourMemberUpdate)) {
    dispatcher->SetFunction(kMoveInFormationCreatorAddress,
                            move_in_formation_creator);
    dispatcher->SetFunction(kMovementOrderExecutorAddress,
                            movement_order_executor);
    dispatcher->SetFunction(kFollowPlayerExecutorAddress,
                            follow_player_executor);
    dispatcher->SetFunction(kFriendlyOrderUpdate168Address, update_168);
    dispatcher->SetFunction(kFriendlyOrderUpdate192Address, update_192);
    g_friendly_order_update_192 = nullptr;
    g_friendly_order_update_168 = nullptr;
    g_follow_player_executor = nullptr;
    g_movement_order_executor = nullptr;
    g_move_in_formation_creator = nullptr;
    g_squad_behaviour_member_update = nullptr;
    return false;
  }

  REXLOG_INFO(
      "[FriendlyOrder] tracing 0x{:08X} (mode array +192) and 0x{:08X} "
      "(mode array +168); mode 1 omits FollowPlayerOrder, mode 2 enables it, "
      "and mode 3 also enables FollowLeaderIntoVehicle",
      kFriendlyOrderUpdate192Address, kFriendlyOrderUpdate168Address);
  REXLOG_INFO(
      "[FriendlyOrder] tracing OrderFollowPlayer executor 0x{:08X}; its target "
      "at order +48 must be non-null before it dispatches movement",
      kFollowPlayerExecutorAddress);
  REXLOG_INFO(
      "[FriendlyOrder] tracing OrderRandomWalk/OrderPatrol/OrderMoveTo "
      "executor 0x{:08X}",
      kMovementOrderExecutorAddress);
  REXLOG_INFO(
      "[FriendlyOrder] tracing SquadBehaviourMoveInFormation creator "
      "0x{:08X}",
      kMoveInFormationCreatorAddress);
  REXLOG_INFO(
      "[FriendlyOrder] tracing MoveInFormation member update 0x{:08X}",
      kSquadBehaviourMemberUpdateAddress);
  REXLOG_INFO("[FriendlyOrder] effective mnk_mode={}",
              rex::cvar::Query<bool>("mnk_mode"));
  return true;
}

// Points the stock single-player startup at another level by rewriting the
// same-length level literal in the mapped Game image (once, when it matches).
void ApplyCampaignLevel(rex::Runtime* runtime) {
  const std::string campaign_level = REXCVAR_GET(campaign_level);
  if (campaign_level.empty()) {
    return;
  }
  char* level_string = runtime->memory()->TranslateVirtual<char*>(kCampaignLevelStringAddress);
  if (std::memcmp(level_string, kDefaultCampaignLevel, sizeof(kDefaultCampaignLevel)) != 0) {
    return;  // already patched, or not the expected image
  }
  const std::string guest_name = "Levels/" + campaign_level;
  if (guest_name.size() != sizeof(kDefaultCampaignLevel) - 1) {
    REXLOG_ERROR("--campaign_level must look like SP_02 (got '{}')", campaign_level);
    return;
  }
  std::memcpy(level_string, guest_name.c_str(), guest_name.size() + 1);
  REXLOG_INFO("--campaign_level: stock startup will load '{}'", guest_name);
}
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

// Best-effort cross-thread PPC stack walk. The context is read while the guest
// thread runs, so values can be torn; every pointer is bounds-checked and a
// bad sample is simply dropped.
struct StackSample {
  uint32_t thread_id;
  uint32_t frames[7];  // lr, then up to six saved return addresses
};

// Reads a big-endian guest word without faulting if the host page is not
// committed (threads are sampled while they start and stop).
bool SafeReadGuestU32(rex::Runtime* runtime, uint32_t guest_address, uint32_t* out) {
  const void* host = runtime->memory()->TranslateVirtual(guest_address);
  uint32_t raw = 0;
  SIZE_T read = 0;
  if (!ReadProcessMemory(GetCurrentProcess(), host, &raw, sizeof(raw), &read) ||
      read != sizeof(raw)) {
    return false;
  }
  *out = _byteswap_ulong(raw);
  return true;
}

bool SampleThread(rex::Runtime* runtime, rex::system::XThread* thread, StackSample* out) {
  auto* state = thread->thread_state();
  if (!state || !state->context()) {
    return false;
  }
  const PPCContext* ctx = state->context();
  uint32_t sp = ctx->r1.u32;
  if (sp < 0x70000000u || sp >= 0x80000000u || (sp & 3) != 0) {
    return false;
  }
  out->thread_id = thread->thread_id();
  out->frames[0] = ctx->lr;
  for (int i = 1; i < 7; ++i) {
    uint32_t next_sp = 0;
    if (!SafeReadGuestU32(runtime, sp, &next_sp) || next_sp <= sp || next_sp - sp > 1024 * 1024 ||
        next_sp >= 0x80000000u || !SafeReadGuestU32(runtime, next_sp - 8, &out->frames[i])) {
      out->frames[i] = 0;
      break;
    }
    sp = next_sp;
  }
  return true;
}

void RunGuestSampler(rex::Runtime* runtime, std::atomic<bool>& stop,
                     std::condition_variable& cv, std::mutex& mutex) {
  using Key = std::array<uint32_t, 8>;  // thread id, lr, then six saved return addresses
  std::map<Key, uint32_t> tops;
  std::map<uint32_t, uint32_t> inclusive;  // any frame address -> samples containing it
  uint32_t samples = 0;
  auto window_start = std::chrono::steady_clock::now();
  const auto window = std::chrono::seconds(REXCVAR_GET(guest_sampler_window_seconds));
  uint32_t window_index = 0;

  while (true) {
    {
      std::unique_lock lock(mutex);
      if (cv.wait_for(lock, std::chrono::milliseconds(50), [&] { return stop.load(); })) {
        return;
      }
    }
    auto* kernel = runtime->kernel_state();
    if (!kernel) {
      continue;
    }
    for (auto& thread : kernel->object_table()->GetObjectsByType<rex::system::XThread>()) {
      StackSample sample{};
      if (!SampleThread(runtime, thread.get(), &sample)) {
        continue;
      }
      ++samples;
      Key key{};
      key[0] = sample.thread_id;
      for (int i = 0; i < 7; ++i) {
        key[i + 1] = sample.frames[i];
      }
      ++tops[key];
      for (uint32_t frame : sample.frames) {
        if (frame) {
          ++inclusive[frame];
        }
      }
    }

    if (std::chrono::steady_clock::now() - window_start >= window) {
      std::vector<std::pair<uint32_t, Key>> sorted_tops;
      for (const auto& [key, count] : tops) {
        sorted_tops.emplace_back(count, key);
      }
      std::sort(sorted_tops.begin(), sorted_tops.end(),
                [](const auto& a, const auto& b) { return a.first > b.first; });
      REXLOG_INFO("[Sampler] window={} samples={} distinct_tops={}", window_index, samples,
                  tops.size());
      for (size_t i = 0; i < sorted_tops.size() && i < 30; ++i) {
        const auto& [count, key] = sorted_tops[i];
        REXLOG_INFO(
            "[Sampler] top n={} thread={} lr={:08X} c0={:08X} c1={:08X} c2={:08X} c3={:08X} "
            "c4={:08X} c5={:08X}",
            count, key[0], key[1], key[2], key[3], key[4], key[5], key[6], key[7]);
      }
      std::vector<std::pair<uint32_t, uint32_t>> sorted_incl;
      for (const auto& [addr, count] : inclusive) {
        sorted_incl.emplace_back(count, addr);
      }
      std::sort(sorted_incl.begin(), sorted_incl.end(),
                [](const auto& a, const auto& b) { return a.first > b.first; });
      std::string line;
      for (size_t i = 0; i < sorted_incl.size() && i < 40; ++i) {
        line += fmt::format("{:08X}:{} ", sorted_incl[i].second, sorted_incl[i].first);
      }
      REXLOG_INFO("[Sampler] inclusive {}", line);
      tops.clear();
      inclusive.clear();
      samples = 0;
      ++window_index;
      window_start = std::chrono::steady_clock::now();
    }
  }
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
  if (REXCVAR_GET(guest_sampler) && runtime && !sampler_thread_.joinable()) {
    sampler_thread_ = std::thread([this, runtime]() {
      RunGuestSampler(runtime, stop_requested_, monitor_condition_, monitor_mutex_);
    });
  }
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
        if (REXCVAR_GET(friendly_order_trace) &&
            !InstallFriendlyOrderTrace(dispatcher)) {
          REXLOG_ERROR(
              "--friendly_order_trace could not install the friendly order hooks");
          return;
        }

        ApplyCampaignLevel(runtime);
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

    thread->EnqueueGuestThreadCallback([dispatcher, runtime]() {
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

      {
        // Diagnostic: what does the level-name global used by the startup routine hold?
        const uint32_t global_ptr = static_cast<uint32_t>(
            *runtime->memory()->TranslateVirtual<rex::be<uint32_t>*>(0x83652F1C));
        std::string text;
        if (global_ptr >= 0x82000000u && global_ptr < 0xA0000000u) {
          const char* c = runtime->memory()->TranslateVirtual<const char*>(global_ptr);
          for (int i = 0; i < 96 && c[i]; ++i) {
            text += (c[i] >= 32 && c[i] < 127) ? c[i] : '.';
          }
        }
        REXLOG_INFO("[Level] global 0x83652F1C -> 0x{:08X} '{}'", global_ptr, text);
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
  if (sampler_thread_.joinable()) {
    sampler_thread_.join();
  }
}

}  // namespace bfbc2
