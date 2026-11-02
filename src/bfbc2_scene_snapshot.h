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

// Identifies a guest draw of one MeshData subset by its index data.
struct StaticDrawSignature {
  uint32_t index_count = 0;
  uint64_t index_hash = 0;
  uint8_t lod = 0;
};

struct StaticSceneInstance {
  SceneAssetIdentity mesh;
  SceneAssetIdentity material;
  std::shared_ptr<const std::vector<StaticSubsetMaterial>> subset_materials;
  // Signatures of every subset in every LOD of the placed mesh, so guest
  // draws of any LOD can be matched to this placement.
  std::shared_ptr<const std::vector<StaticDrawSignature>> draw_signatures;
  std::array<float, 16> transform{};
};

// Matched draws in one pass census group.
struct StaticPassCoverage {
  uint32_t pass_group = 0;
  uint32_t matched_draws = 0;
  uint32_t placed_draws = 0;
};

// Which placements the guest drew in one command frame, from index-data
// signatures. Draws of meshes without a native placement are not visible
// here.
struct StaticCoverage {
  // Draws whose index count matched a signature and were hashed.
  uint32_t candidate_draws = 0;
  // Draws whose index data matched a placed mesh, in any pass.
  uint32_t matched_draws = 0;
  // Matched draws that also mapped to one placement by world translation.
  uint32_t placed_draws = 0;
  uint32_t main_matched_draws = 0;
  uint32_t main_placed_draws = 0;
  // Placed main-pass draws whose guest object-to-clip rows were compared
  // with the native placement and camera, and how many agreed.
  uint32_t clip_checked_draws = 0;
  uint32_t clip_agreeing_draws = 0;
  float max_clip_error = 0.0f;
  bool has_main_pass = false;
  // Sorted, unique placement indices into SceneSnapshot::static_instances.
  std::vector<uint32_t> main_instances;
  std::vector<uint32_t> all_instances;
  // Per census group, in group order; draws past the census group limit are
  // counted only in the totals.
  std::vector<StaticPassCoverage> passes;

  // Every main-pass draw of a placed mesh mapped to a placement.
  bool main_pass_resolved() const {
    return has_main_pass && main_matched_draws == main_placed_draws;
  }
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
  // Present only when draw coverage was collected for this frame.
  std::shared_ptr<const StaticCoverage> coverage;
  SceneSnapshotState state = SceneSnapshotState::kMissingCamera;

  bool complete() const { return state == SceneSnapshotState::kComplete; }
};

class SceneCollector final {
public:
  explicit SceneCollector(size_t maximum_static_instances = 100000);

  void SetContentRevision(uint64_t revision);
  bool SetStaticInstances(std::vector<StaticSceneInstance> instances);
  void RecordCamera(const SceneCamera &camera);
  void RecordCoverage(StaticCoverage coverage);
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
  std::shared_ptr<const StaticCoverage> pending_coverage_;
  std::vector<StaticSceneInstance> pending_instances_;
  bool pending_overflow_ = false;
  std::atomic<std::shared_ptr<const SceneSnapshot>> latest_;
};

} // namespace bfbc2

#endif // BFBC2_SCENE_SNAPSHOT_H_
