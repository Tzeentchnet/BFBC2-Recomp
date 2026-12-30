// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace bfbc2 {

// An FbRB package put together from others: a new index, followed by the
// stored payload of each package. It exists only as this description, and its
// bytes are read from the game's own files.
struct MergedPackage {
  struct Part {
    std::filesystem::path path;
    uint64_t offset = 0;
    uint64_t size = 0;
  };

  std::vector<uint8_t> index;
  std::vector<Part> parts;

  uint64_t size() const;
};

// Reads a merged package like one file. Any thread may call Read.
class MergedPackageReader final {
 public:
  explicit MergedPackageReader(std::shared_ptr<const MergedPackage> package);

  uint64_t size() const { return size_; }

  // Fills the buffer, or as much of it as the file has from offset on.
  bool Read(std::span<uint8_t> buffer, uint64_t offset, size_t& bytes_read,
            std::string& error);

 private:
  std::shared_ptr<const MergedPackage> package_;
  uint64_t size_ = 0;
  std::mutex mutex_;
  // One per part, opened when first read. Guarded by mutex_.
  std::vector<std::ifstream> files_;
};

} // namespace bfbc2
