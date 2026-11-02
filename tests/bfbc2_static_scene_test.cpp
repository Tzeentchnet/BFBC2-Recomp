#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

#include "bfbc2_static_scene.h"

int main(int argc, char **argv) {
  if (argc != 2 && argc != 3) {
    std::fprintf(stderr,
                 "usage: bfbc2_static_scene_test <merged-level-00.fbrb> "
                 "[instances.csv]\n");
    return 2;
  }

  const std::filesystem::path archive_path = argv[1];
  std::error_code filesystem_error;
  bfbc2::EffectivePackageSource source;
  source.logical_path = "levels/sp_02/level-00.fbrb";
  source.host_path = archive_path;
  source.file_size =
      std::filesystem::file_size(archive_path, filesystem_error);
  if (filesystem_error) {
    std::fprintf(stderr, "%s\n", filesystem_error.message().c_str());
    return 1;
  }
  source.last_write_time = static_cast<int64_t>(
      std::filesystem::last_write_time(archive_path, filesystem_error)
          .time_since_epoch()
          .count());
  if (filesystem_error) {
    std::fprintf(stderr, "%s\n", filesystem_error.message().c_str());
    return 1;
  }
  source.revision = 1;
  source.materialized_overlay = true;

  bfbc2::EffectivePackageView view;
  view.revision = 1;
  view.sources.push_back(std::move(source));
  std::vector<bfbc2::StaticSceneInstance> instances;
  bfbc2::StaticSceneLoadStats stats;
  std::string error;
  if (!bfbc2::LoadStaticScene(view, instances, stats, error)) {
    std::fprintf(stderr, "%s\n", error.c_str());
    return 1;
  }
  std::fprintf(stdout,
               "loaded %zu/%zu static instances from %zu groups using %zu "
               "rigid meshes (%zu unresolved, %zu unsupported); resolved "
               "%zu/%zu unique subset materials (%zu layered)\n",
               stats.loaded_instance_count, stats.source_instance_count,
               stats.group_count, stats.unique_mesh_count,
               stats.unresolved_blueprint_count,
               stats.unsupported_mesh_count, stats.textured_material_count,
               stats.material_binding_count, stats.layered_material_count);
  std::fprintf(stdout,
               "scanned %zu MeshData resources (%zu unparsed); %zu draw "
               "signatures are shared with another mesh\n",
               stats.scanned_mesh_count, stats.unparsed_mesh_count,
               stats.shared_signature_count);
  std::unordered_set<std::string> reported_meshes;
  for (const bfbc2::StaticSceneInstance &instance : instances) {
    if (!instance.draw_signatures ||
        !reported_meshes.insert(instance.mesh.resource_path).second) {
      continue;
    }
    for (const bfbc2::StaticDrawSignature &signature :
         *instance.draw_signatures) {
      if (signature.shared) {
        std::fprintf(stdout, "  shared: %s lod %u, %u indices\n",
                     instance.mesh.resource_path.c_str(),
                     unsigned(signature.lod), signature.index_count);
      }
    }
  }
  for (size_t reason = 1;
       reason < static_cast<size_t>(
                    bfbc2::StaticMaterialFallbackReason::kCount);
       ++reason) {
    if (stats.material_fallback_counts[reason] == 0) {
      continue;
    }
    std::fprintf(
        stdout, "  %s: %zu\n",
        bfbc2::StaticMaterialFallbackReasonName(
            static_cast<bfbc2::StaticMaterialFallbackReason>(reason)),
        stats.material_fallback_counts[reason]);
  }
  for (const std::string &diagnostic : stats.material_diagnostics) {
    std::fprintf(stdout, "  diagnostic: %s\n", diagnostic.c_str());
  }
  if (argc == 3) {
    // One row per loaded instance: mesh path, then the 16 transform floats
    // in the order stored in StaticSceneInstance::transform.
    std::FILE *csv = std::fopen(argv[2], "w");
    if (!csv) {
      std::fprintf(stderr, "cannot write %s\n", argv[2]);
      return 1;
    }
    for (const bfbc2::StaticSceneInstance &instance : instances) {
      std::fprintf(csv, "%s", instance.mesh.resource_path.c_str());
      for (float value : instance.transform) {
        std::fprintf(csv, ",%.6g", value);
      }
      std::fprintf(csv, "\n");
    }
    std::fclose(csv);
  }
  std::unordered_set<std::string> reported_subsets;
  for (const bfbc2::StaticSceneInstance &instance : instances) {
    if (!instance.subset_materials ||
        instance.subset_materials->empty()) {
      std::fprintf(stderr, "instance has no classified subset materials\n");
      return 1;
    }
    for (const bfbc2::StaticSubsetMaterial &material :
         *instance.subset_materials) {
      const std::string subset_key =
          instance.mesh.resource_path + "|" + material.subset_name;
      if (reported_subsets.insert(subset_key).second) {
        std::fprintf(
            stdout, "  subset %s: '%s' -> %s%s%s%s\n",
            instance.mesh.resource_path.c_str(),
            material.subset_name.c_str(),
            bfbc2::StaticMaterialFallbackReasonName(
                material.fallback_reason),
            material.textured() ? " " : "",
            material.diffuse_texture.resource_path.c_str(),
            material.layered ? " (layered)" : "");
      }
      if (material.textured() &&
          (material.diffuse_texture.package_path.empty() ||
           material.diffuse_texture.resource_path.empty() ||
           material.diffuse_texture.resource_type != "XenonTexture")) {
        std::fprintf(stderr,
                     "textured subset has an incomplete texture identity\n");
        return 1;
      }
    }
  }
  return stats.group_count == 3 && stats.loaded_instance_count != 0 &&
                 stats.loaded_instance_count == instances.size() &&
                 stats.material_binding_count != 0 &&
                 stats.textured_material_count != 0
             ? 0
             : 1;
}
