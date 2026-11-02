// bfbc2_recomp - ReXGlue Recompiled Project

#ifndef BFBC2_SCENE_SNAPSHOT_H_
#define BFBC2_SCENE_SNAPSHOT_H_

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bfbc2 {

struct SceneCamera {
  std::array<float, 16> view{};
  std::array<float, 16> projection{};
  std::array<float, 16> view_projection{};
};

struct SceneAssetIdentity {
  std::string package_path;
  std::string resource_path;
  std::string resource_type;
  uint64_t payload_identity = 0;
};

enum class StaticMaterialFallbackReason : uint8_t {
  kNone,
  kDepthOnlySubset,
  kNoTextureCoordinates,
  kMaterialDocumentMissing,
  kMaterialDocumentMalformed,
  kShaderDatabaseMissing,
  kShaderSetMissing,
  kShaderSetAmbiguous,
  kSurfaceShaderMissing,
  kShaderEntryMissing,
  kShaderEntryAmbiguous,
  kDiffuseTextureMissing,
  kDiffuseTextureAmbiguous,
  kTextureResourceMissing,
  kTextureResourceAmbiguous,
  kCount,
};

struct StaticSubsetMaterial {
  std::string subset_name;
  SceneAssetIdentity diffuse_texture;
  StaticMaterialFallbackReason fallback_reason =
      StaticMaterialFallbackReason::kMaterialDocumentMissing;

  bool textured() const {
    return fallback_reason == StaticMaterialFallbackReason::kNone;
  }
};

struct StaticSceneInstance {
  SceneAssetIdentity mesh;
  SceneAssetIdentity material;
  std::shared_ptr<const std::vector<StaticSubsetMaterial>> subset_materials;
  std::array<float, 16> transform{};
};

enum class SceneSnapshotState {
  kComplete,
  kMissingCamera,
  kMissingStaticInstances,
  kCaptureOverflow,
};

struct SceneSnapshot {
  // Command-processor swap ordinal that published this snapshot.
  uint64_t frame_token = 0;
  // Guest VdSwap count observed at publication; the guest runs ahead of
  // the command processor, so this is at least frame_token when both
  // counters start together.
  uint64_t guest_frame_token = 0;
  uint64_t content_revision = 0;
  std::chrono::steady_clock::time_point published_at{};
  std::optional<SceneCamera> camera;
  std::shared_ptr<const std::vector<StaticSceneInstance>> static_instances;
  SceneSnapshotState state = SceneSnapshotState::kMissingCamera;

  bool complete() const { return state == SceneSnapshotState::kComplete; }
};

class SceneCollector final {
public:
  explicit SceneCollector(size_t maximum_static_instances = 100000);

  void SetContentRevision(uint64_t revision);
  bool SetStaticInstances(std::vector<StaticSceneInstance> instances);
  void RecordCamera(const SceneCamera &camera);
  bool RecordStaticInstance(const StaticSceneInstance &instance);
  std::shared_ptr<const SceneSnapshot> Publish(uint64_t frame_token,
                                                uint64_t guest_frame_token = 0);
  std::shared_ptr<const SceneSnapshot> latest() const;
  void Reset();

private:
  const size_t maximum_static_instances_;
  mutable std::mutex pending_mutex_;
  uint64_t content_revision_ = 0;
  std::shared_ptr<const std::vector<StaticSceneInstance>>
      persistent_instances_;
  std::optional<SceneCamera> pending_camera_;
  std::vector<StaticSceneInstance> pending_instances_;
  bool pending_overflow_ = false;
  std::atomic<std::shared_ptr<const SceneSnapshot>> latest_;
};

} // namespace bfbc2

#endif // BFBC2_SCENE_SNAPSHOT_H_
