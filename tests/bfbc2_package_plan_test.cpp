#include "bfbc2_fbrb.h"
#include "bfbc2_merged_package.h"
#include "bfbc2_package_plan.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

bool Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                             \
  do {                                                \
    if (!Check((expression), #expression, __LINE__)) \
      return 1;                                       \
  } while (false)

void Write(const fs::path& path, const std::string& text) {
  std::ofstream(path, std::ios::binary) << text;
}

int TestReader(const fs::path& root) {
  Write(root / "a", "xxABCDExx");
  Write(root / "b", "FGH");
  auto package = std::make_shared<bfbc2::MergedPackage>();
  package->index = {'0', '1', '2'};
  package->parts = {{root / "a", 2, 5}, {root / "b", 0, 3}};
  const std::string expected = "012ABCDEFGH";
  CHECK(package->size() == expected.size());

  // Every offset and length, so that each border between parts is crossed.
  bfbc2::MergedPackageReader reader(package);
  std::string error;
  for (size_t offset = 0; offset <= expected.size() + 1; ++offset) {
    for (size_t length = 0; length <= expected.size() + 2; ++length) {
      std::vector<uint8_t> buffer(length, 0xEE);
      size_t bytes_read = 99;
      CHECK(reader.Read(buffer, offset, bytes_read, error));
      const std::string part =
          offset < expected.size() ? expected.substr(offset, length) : "";
      CHECK(bytes_read == part.size());
      CHECK(std::memcmp(buffer.data(), part.data(), part.size()) == 0);
      CHECK(std::all_of(buffer.begin() + part.size(), buffer.end(),
                        [](uint8_t value) { return value == 0xEE; }));
    }
  }

  // A file that is missing or shorter than it was is an error, not zeros.
  package->parts[1].path = root / "missing";
  std::vector<uint8_t> buffer(expected.size());
  size_t bytes_read = 0;
  bfbc2::MergedPackageReader missing(package);
  CHECK(!missing.Read(buffer, 0, bytes_read, error));
  CHECK(error.find("missing") != std::string::npos);
  package->parts[1] = {root / "b", 1, 3};
  bfbc2::MergedPackageReader truncated(package);
  CHECK(!truncated.Read(buffer, 0, bytes_read, error));
  // The rest of the package can still be read afterwards.
  buffer.resize(8);
  CHECK(truncated.Read(buffer, 0, bytes_read, error));
  CHECK(bytes_read == 8 && std::memcmp(buffer.data(), "012ABCDE", 8) == 0);
  return 0;
}

// With a game folder: the packages merged in memory are the same bytes as the
// overlay files, and every level has them.
int TestGame(const fs::path& game, const fs::path& cache) {
  bfbc2::PackagePlan memory;
  std::string error;
  const auto start = std::chrono::steady_clock::now();
  CHECK(bfbc2::PlanPackages(game, cache, "", memory, error));
  const double milliseconds =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  std::printf("%zu aliases, %zu merged packages, %zu warnings, planned in %.0f ms\n",
              memory.aliases.size(), memory.merged_packages.size(), memory.warnings.size(),
              milliseconds);
  CHECK(memory.source_count == 330);
  CHECK(memory.overlay_count == 0);
  CHECK(memory.warnings.empty());
  CHECK(memory.aliases.size() + memory.merged_packages.size() == 330);
  CHECK(!fs::exists(memory.cache_directory));
  for (const char* level : {"sp_01", "sp_02", "sp_03", "sp_003_b", "sp_04", "sp_004_b", "sp_005",
                            "sp_005_b", "sp_006", "sp_007", "sp_008", "sp_008_b", "sp_009"}) {
    const std::string folder = std::string("\\levels\\") + level + "\\";
    CHECK(std::count_if(memory.merged_packages.begin(), memory.merged_packages.end(),
                        [&](const bfbc2::MergedPackageAlias& alias) {
                          std::string source = alias.source;
                          std::transform(source.begin(), source.end(), source.begin(),
                                         [](unsigned char c) { return char(std::tolower(c)); });
                          return source.find(folder) != std::string::npos;
                        }) == 3);
  }

  bfbc2::PackagePlan disk;
  CHECK(bfbc2::PlanPackages(game, cache, "levels/sp_02", disk, error));
  CHECK(disk.overlay_count == 3);
  CHECK(disk.merged_packages.size() + 3 == memory.merged_packages.size());
  size_t compared = 0;
  for (const bfbc2::PackageAlias& alias : disk.aliases) {
    if (!alias.target.starts_with(bfbc2::kPackageCacheDevice)) {
      continue;
    }
    const auto merged = std::find_if(
        memory.merged_packages.begin(), memory.merged_packages.end(),
        [&](const bfbc2::MergedPackageAlias& value) { return value.source == alias.source; });
    CHECK(merged != memory.merged_packages.end());
    const fs::path file =
        disk.cache_directory / alias.target.substr(bfbc2::kPackageCacheDevice.size() + 1);
    CHECK(fs::file_size(file) == merged->package->size());
    std::ifstream input(file, std::ios::binary);
    bfbc2::MergedPackageReader reader(merged->package);
    // An odd size, so that reads do not line up with the parts.
    std::vector<uint8_t> left(3'000'017), right(left.size());
    for (uint64_t offset = 0; offset < reader.size(); offset += left.size()) {
      input.read(reinterpret_cast<char*>(left.data()), std::streamsize(left.size()));
      size_t bytes_read = 0;
      CHECK(reader.Read(right, offset, bytes_read, error));
      CHECK(bytes_read == size_t(input.gcount()));
      CHECK(std::memcmp(left.data(), right.data(), bytes_read) == 0);
    }
    ++compared;
  }
  CHECK(compared == 3);
  std::puts("merged packages equal the overlay files");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const fs::path root =
      fs::temp_directory_path() /
      ("bfbc2-package-plan-test-" +
       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(root);
  int result = TestReader(root);
  if (result == 0 && argc > 1) {
    result = TestGame(argv[1], root / "cache");
  }
  std::error_code ignored;
  fs::remove_all(root, ignored);
  if (result == 0) {
    std::puts("package plan tests passed");
  }
  return result;
}
