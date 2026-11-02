// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_draw_coverage.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bfbc2 {
namespace {

void SortUnique(std::vector<uint32_t> &values) {
  std::sort(values.begin(), values.end());
  values.erase(std::unique(values.begin(), values.end()), values.end());
}

} // namespace

StaticCoverageIndex::StaticCoverageIndex(
    const std::vector<StaticSceneInstance> &instances,
    float translation_tolerance, float rotation_tolerance)
    : translation_tolerance_squared_(translation_tolerance *
                                     translation_tolerance),
      rotation_tolerance_(rotation_tolerance) {
  transforms_.reserve(instances.size());
  for (size_t index = 0; index < instances.size(); ++index) {
    const StaticSceneInstance &instance = instances[index];
    transforms_.push_back(instance.transform);
    if (!instance.draw_signatures) {
      continue;
    }
    for (const StaticDrawSignature &signature : *instance.draw_signatures) {
      index_counts_.insert(signature.index_count);
      std::vector<uint32_t> &placements =
          signatures_[Key(signature.index_count, signature.index_hash)];
      // Several subsets or LODs of one mesh can share index data.
      if (placements.empty() || placements.back() != index) {
        placements.push_back(static_cast<uint32_t>(index));
      }
    }
  }
}

uint64_t StaticCoverageIndex::Key(uint32_t index_count, uint64_t index_hash) {
  return index_hash ^ (uint64_t(index_count) * 0x9E3779B97F4A7C15ull);
}

bool StaticCoverageIndex::HasSignature(uint32_t index_count,
                                       uint64_t index_hash) const {
  return signatures_.contains(Key(index_count, index_hash));
}

std::optional<CoverageInstanceMatch> StaticCoverageIndex::FindInstance(
    uint32_t index_count, uint64_t index_hash,
    std::span<const CoverageWorldCandidate> candidates) const {
  const auto placements = signatures_.find(Key(index_count, index_hash));
  if (placements == signatures_.end()) {
    return std::nullopt;
  }
  std::optional<CoverageInstanceMatch> best;
  float best_distance = std::numeric_limits<float>::infinity();
  for (const uint32_t placement : placements->second) {
    const std::array<float, 16> &transform = transforms_[placement];
    for (size_t candidate = 0; candidate < candidates.size(); ++candidate) {
      // Guest row r is column r of the row-vector DBX transform, so element
      // (r, k) is transform[k * 4 + r]; the translation is column 3.
      const GuestWorldRows &world = candidates[candidate].world;
      float distance = 0.0f;
      float rotation_error = 0.0f;
      for (size_t row = 0; row < 3; ++row) {
        const float delta = world[row * 4 + 3] - transform[12 + row];
        distance += delta * delta;
        for (size_t column = 0; column < 3; ++column) {
          rotation_error = std::max(
              rotation_error, std::abs(world[row * 4 + column] -
                                       transform[column * 4 + row]));
        }
      }
      if (distance <= translation_tolerance_squared_ &&
          rotation_error <= rotation_tolerance_ && distance < best_distance) {
        best = CoverageInstanceMatch{placement, candidate};
        best_distance = distance;
      }
    }
  }
  return best;
}

float StaticCoverageIndex::ClipError(
    uint32_t instance, const std::array<float, 16> &view_projection,
    const GuestClipRows &guest) const {
  const std::array<float, 16> &transform = transforms_[instance];
  float error = 0.0f;
  float magnitude = 0.0f;
  for (const size_t row : {size_t(0), size_t(1), size_t(3)}) {
    for (size_t column = 0; column < 4; ++column) {
      // Native object-to-clip (transform * view_projection), element
      // (column, row), corresponds to guest row `row`, column `column`.
      float native = 0.0f;
      for (size_t k = 0; k < 4; ++k) {
        native += transform[column * 4 + k] * view_projection[k * 4 + row];
      }
      error = std::max(error, std::abs(guest[row * 4 + column] - native));
      magnitude = std::max(magnitude, std::abs(native));
    }
  }
  return magnitude > 0.0f ? error / magnitude
                          : std::numeric_limits<float>::infinity();
}

void DrawCoverageCollector::AddMatch(std::optional<size_t> pass_group,
                                     std::optional<uint32_t> instance,
                                     std::optional<GuestClipRows> clip) {
  ++candidate_draws_;
  matches_.push_back({pass_group, instance, clip});
}

StaticCoverage DrawCoverageCollector::EndFrame(
    std::span<const size_t> main_groups, const StaticCoverageIndex *index,
    const std::array<float, 16> *view_projection) {
  StaticCoverage coverage;
  coverage.candidate_draws = candidate_draws_;
  coverage.has_main_pass = !main_groups.empty();
  for (const Match &match : matches_) {
    const bool main =
        match.pass_group &&
        std::find(main_groups.begin(), main_groups.end(),
                  *match.pass_group) != main_groups.end();
    StaticPassCoverage *pass = nullptr;
    if (match.pass_group) {
      const auto found = std::find_if(
          coverage.passes.begin(), coverage.passes.end(),
          [&](const StaticPassCoverage &candidate) {
            return candidate.pass_group == *match.pass_group;
          });
      pass = found != coverage.passes.end()
                 ? &*found
                 : &coverage.passes.emplace_back(StaticPassCoverage{
                       uint32_t(*match.pass_group)});
      ++pass->matched_draws;
    }
    ++coverage.matched_draws;
    if (main) {
      ++coverage.main_matched_draws;
    }
    if (!match.instance) {
      continue;
    }
    if (pass) {
      ++pass->placed_draws;
    }
    ++coverage.placed_draws;
    coverage.all_instances.push_back(*match.instance);
    if (main) {
      ++coverage.main_placed_draws;
      coverage.main_instances.push_back(*match.instance);
      if (index && view_projection && match.clip) {
        const float error =
            index->ClipError(*match.instance, *view_projection, *match.clip);
        ++coverage.clip_checked_draws;
        if (error <= kClipAgreementTolerance) {
          ++coverage.clip_agreeing_draws;
        }
        coverage.max_clip_error = std::max(coverage.max_clip_error, error);
      }
    }
  }
  SortUnique(coverage.all_instances);
  SortUnique(coverage.main_instances);
  std::sort(coverage.passes.begin(), coverage.passes.end(),
            [](const StaticPassCoverage &left,
               const StaticPassCoverage &right) {
              return left.pass_group < right.pass_group;
            });
  Reset();
  return coverage;
}

void DrawCoverageCollector::Reset() {
  candidate_draws_ = 0;
  matches_.clear();
}

} // namespace bfbc2
