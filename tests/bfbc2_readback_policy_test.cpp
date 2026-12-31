#include <cstdio>
#include <cstdlib>

#include <rex/graphics/util/readback.h>

#ifdef _WIN32
#include <rex/graphics/d3d12/queue_fence.h>
#endif

namespace {

using rex::graphics::readback::DelayedReadbackAction;
using rex::graphics::readback::DeliveryResult;
using rex::graphics::readback::HasPendingSubmission;
using rex::graphics::readback::NewestCopies;
using rex::graphics::readback::SelectDelayedReadback;
using rex::graphics::readback::SlotState;

bool Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                            \
  do {                                               \
    if (!Check((expression), #expression, __LINE__)) \
      return false;                                  \
  } while (false)

bool Run() {
  constexpr uint32_t kSize = 4096;
  const SlotState complete{true, true, kSize, kSize, 7, 7};
  const SlotState pending{true, true, kSize, kSize, 7, 6};
  const SlotState unwritten{true, true, kSize, kSize, 0, 7};
  const SlotState missing{false, true, kSize, kSize, 7, 7};
  const SlotState unmapped{true, false, kSize, kSize, 7, 7};
  const SlotState undersized_allocation{true, true, kSize - 1, kSize, 7, 7};
  const SlotState undersized_write{true, true, kSize, kSize - 1, 7, 7};

  CHECK(SelectDelayedReadback(complete, kSize, true) == DelayedReadbackAction::kCopyPrevious);
  CHECK(SelectDelayedReadback(pending, kSize, true) == DelayedReadbackAction::kWaitForCurrent);
  CHECK(SelectDelayedReadback(unwritten, kSize, true) == DelayedReadbackAction::kWaitForCurrent);
  CHECK(SelectDelayedReadback(missing, kSize, true) == DelayedReadbackAction::kWaitForCurrent);
  CHECK(SelectDelayedReadback(unmapped, kSize, true) == DelayedReadbackAction::kWaitForCurrent);
  CHECK(SelectDelayedReadback(undersized_allocation, kSize, true) ==
        DelayedReadbackAction::kWaitForCurrent);
  CHECK(SelectDelayedReadback(undersized_write, kSize, true) ==
        DelayedReadbackAction::kWaitForCurrent);
  CHECK(SelectDelayedReadback(complete, kSize, false) == DelayedReadbackAction::kSkipPrevious);
  CHECK(SelectDelayedReadback(pending, kSize, false) == DelayedReadbackAction::kSkipPrevious);
  CHECK(SelectDelayedReadback(unwritten, kSize, false) == DelayedReadbackAction::kWaitForCurrent);
  CHECK(SelectDelayedReadback(missing, kSize, false) == DelayedReadbackAction::kWaitForCurrent);

  CHECK(HasPendingSubmission(7, 6));
  CHECK(!HasPendingSubmission(7, 7));
  CHECK(!HasPendingSubmission(0, 0));
  return true;
}

// Two unrelated images resolved to one range in turn, as BFBC2 does with the
// masks of its grass.
bool NewestCopyOfReusedRange() {
  constexpr uint32_t kAddress = 0x10000;
  constexpr uint32_t kLength = 0x4000;
  const char first = 0, second = 0, other = 0;
  NewestCopies copies;
  const void* data = nullptr;
  uint32_t offset = 0;
  const auto deliver = [&](uint32_t address, uint32_t length, uint64_t after_serial) {
    data = nullptr;
    return copies.Deliver(address, length, after_serial,
                          [&](const NewestCopies::Copy& copy, uint32_t copy_offset) {
                            data = copy.data;
                            offset = copy_offset;
                          });
  };

  CHECK(copies.serial() == 0);
  CHECK(deliver(kAddress, kLength, 0) == DeliveryResult::kNone);

  copies.Record(kAddress, kLength, &first, 0, 5, true);
  CHECK(copies.serial() == 1);
  CHECK(deliver(kAddress, kLength, 0) == DeliveryResult::kPending);
  CHECK(!data);
  copies.SetCompletedSubmission(5);
  CHECK(deliver(kAddress, kLength, 0) == DeliveryResult::kDelivered);
  CHECK(data == &first && offset == 0);

  // The second image is requested now, so the first one is not an answer.
  const uint64_t request = copies.serial();
  CHECK(deliver(kAddress, kLength, request) == DeliveryResult::kNone);
  copies.Record(kAddress + kLength, kLength, &other, 0, 5, true);
  CHECK(deliver(kAddress, kLength, request) == DeliveryResult::kNone);
  copies.Record(kAddress, kLength, &second, 0, 6, true);
  CHECK(deliver(kAddress, kLength, request) == DeliveryResult::kPending);
  CHECK(!data);
  copies.SetCompletedSubmission(6);
  CHECK(deliver(kAddress, kLength, request) == DeliveryResult::kDelivered);
  CHECK(data == &second);

  // A draw of the third image was left out.
  copies.Record(kAddress, kLength, &first, 0, 6, false);
  CHECK(deliver(kAddress, kLength, copies.serial() - 1) == DeliveryResult::kIncomplete);
  CHECK(data == &first);
  copies.Record(kAddress, kLength, &second, 0, 6, true);

  // Part of a range, and more than a range.
  CHECK(deliver(kAddress + 0x1000, 0x1000, request) == DeliveryResult::kDelivered);
  CHECK(data == &second && offset == 0x1000);
  CHECK(deliver(kAddress, kLength + 1, request) == DeliveryResult::kNone);

  copies.Forget(&second);
  CHECK(deliver(kAddress, kLength, 0) == DeliveryResult::kNone);
  CHECK(deliver(kAddress + kLength, kLength, 0) == DeliveryResult::kDelivered);

  // Submissions are numbered from the beginning, serials are not.
  copies.Reset();
  CHECK(deliver(kAddress + kLength, kLength, 0) == DeliveryResult::kNone);
  copies.Record(kAddress, kLength, &first, 0, 1, true);
  CHECK(copies.serial() == 6);
  CHECK(deliver(kAddress, kLength, 5) == DeliveryResult::kPending);
  return true;
}

#ifdef _WIN32
struct FakeFence {
  HRESULT result = S_OK;
  int calls = 0;

  HRESULT SetEventOnCompletion(uint64_t, HANDLE) {
    ++calls;
    return result;
  }
};

struct FakeQueue {
  HRESULT result = S_OK;
  int calls = 0;

  HRESULT Signal(FakeFence*, uint64_t) {
    ++calls;
    return result;
  }
};

bool FenceSignalResults() {
  FakeQueue queue;
  FakeFence fence;
  HANDLE event = nullptr;

  CHECK(rex::graphics::d3d12::SignalQueueFenceAndArmEvent(&queue, &fence, 1, event) == S_OK);
  CHECK(queue.calls == 1);
  CHECK(fence.calls == 1);
  queue.result = E_FAIL;
  CHECK(rex::graphics::d3d12::SignalQueueFenceAndArmEvent(&queue, &fence, 2, event) == E_FAIL);
  CHECK(queue.calls == 2);
  CHECK(fence.calls == 1);
  queue.result = S_OK;
  fence.result = E_FAIL;
  CHECK(rex::graphics::d3d12::SignalQueueFenceAndArmEvent(&queue, &fence, 3, event) == E_FAIL);
  CHECK(queue.calls == 3);
  CHECK(fence.calls == 2);
  return true;
}
#endif

}  // namespace

int main() {
  if (!Run() || !NewestCopyOfReusedRange()) {
    return EXIT_FAILURE;
  }
#ifdef _WIN32
  if (!FenceSignalResults()) {
    return EXIT_FAILURE;
  }
#endif
  std::puts("Readback readiness checks passed.");
  return EXIT_SUCCESS;
}
