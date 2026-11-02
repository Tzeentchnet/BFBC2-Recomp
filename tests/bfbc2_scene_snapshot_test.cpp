#include <array>
#include <cstdio>

#include "bfbc2_scene_snapshot.h"

namespace {

bool Check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                                                      \
  do {                                                                         \
    if (!Check(bool(expression), #expression, __LINE__)) {                     \
      return false;                                                            \
    }                                                                          \
  } while (false)

bool Run() {
  bfbc2::SceneCollector collector(1);
  CHECK(!collector.latest());

  auto first = collector.Publish(7);
  CHECK(first->frame_token == 7);
  CHECK(first->state == bfbc2::SceneSnapshotState::kMissingCamera);

  bfbc2::SceneCamera camera;
  camera.view[0] = 1.0f;
  collector.SetContentRevision(42);
  collector.RecordCamera(camera);
  auto camera_only = collector.Publish(8);
  CHECK(camera_only->content_revision == 42);
  CHECK(camera_only->camera.has_value());
  CHECK(camera_only->state ==
        bfbc2::SceneSnapshotState::kMissingStaticInstances);

  bfbc2::StaticSceneInstance instance;
  instance.mesh.package_path = "game:levels/sp_02/level-00.fbrb";
  instance.mesh.resource_path = "objects/test.res";
  instance.mesh.resource_type = "MeshData";
  instance.transform[0] = 1.0f;
  collector.RecordCamera(camera);
  CHECK(collector.RecordStaticInstance(instance));
  auto complete = collector.Publish(9);
  CHECK(complete->complete());
  CHECK(complete->static_instances->size() == 1);
  CHECK(collector.latest() == complete);

  collector.RecordCamera(camera);
  CHECK(collector.RecordStaticInstance(instance));
  CHECK(!collector.RecordStaticInstance(instance));
  auto overflow = collector.Publish(10);
  CHECK(overflow->state == bfbc2::SceneSnapshotState::kCaptureOverflow);

  auto reset_frame = collector.Publish(11);
  CHECK(!reset_frame->static_instances);
  CHECK(reset_frame->state == bfbc2::SceneSnapshotState::kMissingCamera);

  std::vector<bfbc2::StaticSceneInstance> persistent(1);
  CHECK(collector.SetStaticInstances(std::move(persistent)));
  collector.RecordCamera(camera);
  auto persistent_frame = collector.Publish(12);
  CHECK(persistent_frame->static_instances->size() == 1);
  collector.RecordCamera(camera);
  auto reused_frame = collector.Publish(13);
  CHECK(reused_frame->static_instances ==
        persistent_frame->static_instances);
  collector.Reset();
  CHECK(!collector.latest());
  return true;
}

} // namespace

int main() { return Run() ? 0 : 1; }
