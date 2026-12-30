#include "bfbc2_save_import.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

namespace fs = std::filesystem;

constexpr uint64_t kOldXuid = 0xB13E07DFF9AB6772;
constexpr uint64_t kNewXuid = 0xB13EBABEBABEBABE;
constexpr uint32_t kTitleId = 0x454108A8;
constexpr const char* kSave = "454108A8/00000001/PROF_SAVE/PROF_SAVE";
constexpr const char* kHeader = "454108A8/Headers/00000001/PROF_SAVE.header";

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
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << text;
}

std::string Read(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

int Run(const fs::path& root) {
  using bfbc2::ImportSavedData;
  using bfbc2::SaveImport;
  const fs::path old_profile = root / "B13E07DFF9AB6772";
  const fs::path new_profile = root / "B13EBABEBABEBABE";
  std::string error;

  // A new player: nothing to import, and nothing is created.
  CHECK(ImportSavedData(root, kOldXuid, kNewXuid, kTitleId, error) ==
        SaveImport::kNotNeeded);
  CHECK(error.empty());
  CHECK(!fs::exists(new_profile));

  // An old save is copied with its header, and stays where it was.
  Write(old_profile / kSave, "old save");
  Write(old_profile / kHeader, "header");
  CHECK(ImportSavedData(root, kOldXuid, kNewXuid, kTitleId, error) ==
        SaveImport::kImported);
  CHECK(Read(new_profile / kSave) == "old save");
  CHECK(Read(new_profile / kHeader) == "header");
  CHECK(Read(old_profile / kSave) == "old save");
  CHECK(!fs::exists(new_profile / "454108A8.importing"));

  // Later starts keep the progress made since.
  Write(new_profile / kSave, "new save");
  CHECK(ImportSavedData(root, kOldXuid, kNewXuid, kTitleId, error) ==
        SaveImport::kNotNeeded);
  CHECK(Read(new_profile / kSave) == "new save");

  // The rest of an interrupted copy does not count as a save.
  fs::remove_all(new_profile);
  Write(new_profile / "454108A8.importing" / "00000001" / "half", "x");
  CHECK(ImportSavedData(root, kOldXuid, kNewXuid, kTitleId, error) ==
        SaveImport::kImported);
  CHECK(Read(new_profile / kSave) == "old save");
  CHECK(!fs::exists(new_profile / "454108A8" / "00000001" / "half"));

  // A copy that cannot be made is reported, and the old save is untouched.
  fs::remove_all(new_profile);
  Write(new_profile, "a file where the folder has to be");
  CHECK(ImportSavedData(root, kOldXuid, kNewXuid, kTitleId, error) ==
        SaveImport::kFailed);
  CHECK(!error.empty());
  CHECK(Read(old_profile / kSave) == "old save");
  return 0;
}

}  // namespace

int main() {
  const fs::path root =
      fs::temp_directory_path() /
      ("bfbc2-save-import-test-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(root);
  const int result = Run(root);
  std::error_code ignored;
  fs::remove_all(root, ignored);
  if (result == 0) {
    std::puts("save import tests passed");
  }
  return result;
}
