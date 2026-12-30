#include "bfbc2_save_import.h"

#include <format>
#include <system_error>

namespace bfbc2 {
namespace {

namespace fs = std::filesystem;

std::string Utf8(const fs::path& path) {
  const std::u8string text = path.u8string();
  return {text.begin(), text.end()};
}

}  // namespace

SaveImport ImportSavedData(const fs::path& user_root, uint64_t from_xuid,
                           uint64_t to_xuid, uint32_t title_id,
                           std::string& error) {
  error.clear();
  const std::string title = std::format("{:08X}", title_id);
  const fs::path from = user_root / std::format("{:016X}", from_xuid) / title;
  const fs::path profile = user_root / std::format("{:016X}", to_xuid);
  const fs::path to = profile / title;

  std::error_code code;
  const bool has_old = fs::is_directory(from, code);
  if (!has_old) {
    // A missing folder also sets an error code; it is the usual case.
    return SaveImport::kNotNeeded;
  }
  const bool has_new = fs::exists(to, code);
  if (code) {
    error = "cannot inspect '" + Utf8(to) + "': " + code.message();
    return SaveImport::kFailed;
  }
  if (has_new) {
    return SaveImport::kNotNeeded;
  }

  // Copied under another name first, so that an interrupted copy is never
  // taken for a finished one.
  const fs::path partial = profile / (title + ".importing");
  fs::remove_all(partial, code);
  if (!code) {
    fs::create_directories(profile, code);
  }
  if (!code) {
    fs::copy(from, partial, fs::copy_options::recursive, code);
  }
  if (!code) {
    fs::rename(partial, to, code);
  }
  if (code) {
    error = "cannot copy '" + Utf8(from) + "' to '" + Utf8(to) +
            "': " + code.message();
    std::error_code ignored;
    fs::remove_all(partial, ignored);
    return SaveImport::kFailed;
  }
  return SaveImport::kImported;
}

}  // namespace bfbc2
