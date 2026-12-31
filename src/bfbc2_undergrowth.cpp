#include "bfbc2_undergrowth.h"

#include <array>
#include <cstdint>
#include <unordered_map>

#include <rex/graphics/command_processor.h>
#include <rex/graphics/graphics_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>

#include "generated/default/bfbc2_recomp_init.h"

namespace bfbc2 {
namespace {

// Game.xex builds the grass ("undergrowth") in cells of terrain around the
// camera. The GPU draws a mask of the plants of a cell into three small
// textures, a query tells the game when they are ready, and jobs on the CPU read
// them. Only a few cells are built at once, in slots that keep their textures.
// With delayed resolve readback, the CPU would find the mask of the cell that
// used the slot before, so plants would stand in wrong places or be missing.
//
// A mask is drawn only once. The renderer leaves out draws whose pipeline is
// still being created, and each kind of ground has its own shader, so on the
// first visit of a place its mask can be empty and the ground would stay bare.
// Such a mask has to be drawn again.
//
// This function runs once per frame and starts the jobs whose query is done. It
// is only called through the vtable of the undergrowth.
constexpr uint32_t kUpdateCellsAddress = 0x8328BC88;

constexpr uint32_t kCells = 84;
constexpr uint32_t kCellBytes = 48;
constexpr uint32_t kCellState = 40;
constexpr uint32_t kCellStateWaiting = 1;
constexpr uint32_t kCellStateMaskRequested = 2;
constexpr uint32_t kCellStateBuilt = 5;  // The slot can be released.
constexpr uint32_t kCellStateDone = 6;

constexpr uint32_t kCellPlants = 88;
constexpr uint32_t kCellPlantsBytes = 272;
constexpr uint32_t kCellPlantsCount = 256;
constexpr uint32_t kCellPlantsTexture = 264;  // Drawn together with the mask.

constexpr uint32_t kSlotCount = 92;
constexpr uint32_t kSlots = 96;
constexpr uint32_t kSlotBytes = 48;  // Begins with the index of the cell or -1.
constexpr uint32_t kMaxSlots = 32;

constexpr uint32_t kSettings = 220;
constexpr uint32_t kSettingsMaskSize = 92;  // Texels per side, 4 bytes each.
constexpr uint32_t kMaskTextures = 308;     // Per slot: texture and query.
constexpr uint32_t kMaskTextureBytes = 8;
constexpr uint32_t kTextureSurfaces = 44;
constexpr uint32_t kSurfacesPerMask = 3;
constexpr uint32_t kSurfaceData = 156;

// The host GPU needs one to three frames. If a mask is not there after this
// many, it will not come.
constexpr uint32_t kMaxFramesToWait = 60;
// A repeated mask takes about four frames.
constexpr uint32_t kMaxRepeats = 200;

struct MaskRequest {
  uint64_t readback_serial;
  uint32_t frames_waited;
};

enum class MaskState { kPending, kIncomplete, kReady };

PPCFunc* g_update_cells = nullptr;
// By mask texture. Only the render thread updates the cells.
std::unordered_map<uint32_t, MaskRequest> g_mask_requests;
// How often the mask of a cell was drawn again, by cell.
std::unordered_map<uint32_t, uint32_t> g_repeats;

rex::graphics::CommandProcessor* GetCommandProcessor() {
  auto* graphics = dynamic_cast<rex::graphics::GraphicsSystem*>(
      rex::Runtime::instance()->graphics_system());
  return graphics ? graphics->command_processor() : nullptr;
}

uint32_t GetMaskTexture(uint8_t* base, uint32_t undergrowth, uint32_t slot) {
  return REX_LOAD_U32(REX_LOAD_U32(undergrowth + kMaskTextures) + slot * kMaskTextureBytes);
}

// Address of the cell in the slot, 0 without one.
uint32_t GetCell(uint8_t* base, uint32_t undergrowth, uint32_t slot, uint32_t* index = nullptr) {
  const uint32_t cell = REX_LOAD_U32(REX_LOAD_U32(undergrowth + kSlots) + slot * kSlotBytes);
  if (index) {
    *index = cell;
  }
  return cell != UINT32_MAX ? REX_LOAD_U32(undergrowth + kCells) + cell * kCellBytes : 0;
}

bool IsMaskRequested(uint8_t* base, uint32_t undergrowth, uint32_t slot) {
  const uint32_t cell = GetCell(base, undergrowth, slot);
  return cell && REX_LOAD_U32(cell + kCellState) == kCellStateMaskRequested;
}

// Copies the mask to guest memory if the host GPU has finished it.
MaskState DeliverMask(uint8_t* base, uint32_t undergrowth, uint32_t mask, uint32_t plants,
                      uint64_t after_serial,
                      rex::graphics::CommandProcessor& command_processor) {
  using rex::graphics::readback::DeliveryResult;
  auto* memory = rex::Runtime::instance()->memory();
  const auto deliver = [&](uint32_t texture, uint32_t surface_index, uint32_t length) {
    const uint32_t surface = REX_LOAD_U32(texture + kTextureSurfaces + surface_index * 4);
    const uint32_t data = surface ? REX_LOAD_U32(surface + kSurfaceData) : 0;
    return data ? command_processor.DeliverResolveReadback(memory->GetPhysicalAddress(data),
                                                           length, after_serial)
                : DeliveryResult::kDelivered;
  };

  const uint32_t size =
      REX_LOAD_U32(REX_LOAD_U32(undergrowth + kSettings) + kSettingsMaskSize);
  MaskState state = MaskState::kReady;
  for (uint32_t i = 0; i < kSurfacesPerMask; ++i) {
    switch (deliver(mask, i, size * size * 4)) {
      case DeliveryResult::kNone:
      case DeliveryResult::kPending:
        return MaskState::kPending;
      case DeliveryResult::kIncomplete:
        state = MaskState::kIncomplete;
        break;
      case DeliveryResult::kDelivered:
        break;
    }
  }
  // Only the GPU reads this texture, so a part is enough to see if it is complete.
  if (const uint32_t texture = REX_LOAD_U32(plants + kCellPlantsTexture)) {
    for (uint32_t i = 0; i < kSurfacesPerMask; ++i) {
      if (deliver(texture, i, 4) == DeliveryResult::kIncomplete) {
        state = MaskState::kIncomplete;
      }
    }
  }
  return state;
}

void UpdateCells(PPCContext& ctx, uint8_t* base) {
  const uint32_t undergrowth = ctx.r3.u32;
  const uint32_t slot_count = REX_LOAD_U32(undergrowth + kSlotCount);
  auto* command_processor = GetCommandProcessor();
  // Without readback there is nothing to wait for.
  const uint64_t readback_serial =
      command_processor ? command_processor->GetResolveReadbackSerial() : 0;
  if (!readback_serial || slot_count > kMaxSlots) {
    g_update_cells(ctx, base);
    return;
  }

  std::array<bool, kMaxSlots> was_requested{};
  std::array<bool, kMaxSlots> is_incomplete{};
  bool wait = false;
  for (uint32_t slot = 0; slot < slot_count; ++slot) {
    was_requested[slot] = IsMaskRequested(base, undergrowth, slot);
    if (!was_requested[slot]) {
      continue;
    }
    const auto request = g_mask_requests.find(GetMaskTexture(base, undergrowth, slot));
    if (request == g_mask_requests.end()) {
      continue;
    }
    uint32_t cell_index = 0;
    GetCell(base, undergrowth, slot, &cell_index);
    const uint32_t plants =
        REX_LOAD_U32(undergrowth + kCellPlants) + cell_index * kCellPlantsBytes;
    const MaskState state = DeliverMask(base, undergrowth, request->first, plants,
                                        request->second.readback_serial, *command_processor);
    if (state != MaskState::kPending) {
      is_incomplete[slot] = state == MaskState::kIncomplete;
    } else if (++request->second.frames_waited <= kMaxFramesToWait) {
      wait = true;
    } else {
      static bool reported = false;
      if (!reported) {
        reported = true;
        REXLOG_WARN("Grass: a mask was not read back in {} frames", kMaxFramesToWait);
      }
    }
  }
  if (wait) {
    return;
  }

  // The game releases the slot of a cell that is built. It gets an incomplete one
  // as built without plants, and then as one that still waits for its mask.
  std::array<uint32_t, kMaxSlots> repeated_cells{};
  for (uint32_t slot = 0; slot < slot_count; ++slot) {
    if (!was_requested[slot]) {
      continue;
    }
    g_mask_requests.erase(GetMaskTexture(base, undergrowth, slot));
    uint32_t cell_index = 0;
    const uint32_t cell = GetCell(base, undergrowth, slot, &cell_index);
    if (!is_incomplete[slot]) {
      g_repeats.erase(cell_index);
    } else if (++g_repeats[cell_index] <= kMaxRepeats) {
      REX_STORE_U32(REX_LOAD_U32(undergrowth + kCellPlants) + cell_index * kCellPlantsBytes +
                        kCellPlantsCount,
                    0);
      REX_STORE_U32(cell + kCellState, kCellStateBuilt);
      repeated_cells[slot] = cell;
    } else {
      REXLOG_WARN("Grass: a mask was still incomplete after {} repeats", kMaxRepeats);
      g_repeats.erase(cell_index);
    }
  }

  g_update_cells(ctx, base);

  for (uint32_t slot = 0; slot < slot_count; ++slot) {
    if (repeated_cells[slot] &&
        REX_LOAD_U32(repeated_cells[slot] + kCellState) == kCellStateDone) {
      REX_STORE_U32(repeated_cells[slot] + kCellState, kCellStateWaiting);
    }
    // A slot can be released and used again in the same frame.
    if ((!was_requested[slot] || repeated_cells[slot]) &&
        IsMaskRequested(base, undergrowth, slot)) {
      g_mask_requests[GetMaskTexture(base, undergrowth, slot)] = {readback_serial, 0};
    }
  }
}

}  // namespace

bool InstallUndergrowthMaskFix(rex::runtime::FunctionDispatcher& dispatcher) {
  g_update_cells = dispatcher.GetFunction(kUpdateCellsAddress);
  return g_update_cells && dispatcher.SetFunction(kUpdateCellsAddress, &UpdateCells);
}

}  // namespace bfbc2
