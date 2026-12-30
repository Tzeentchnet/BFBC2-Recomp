// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_merged_package.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace bfbc2 {

uint64_t MergedPackage::size() const {
  uint64_t total = index.size();
  for (const Part& part : parts) {
    total += part.size;
  }
  return total;
}

MergedPackageReader::MergedPackageReader(std::shared_ptr<const MergedPackage> package)
    : package_(std::move(package)), size_(package_->size()), files_(package_->parts.size()) {}

bool MergedPackageReader::Read(std::span<uint8_t> buffer, uint64_t offset, size_t& bytes_read,
                               std::string& error) {
  bytes_read = 0;
  if (offset >= size_) {
    return true;
  }
  buffer = buffer.first(static_cast<size_t>(std::min<uint64_t>(buffer.size(), size_ - offset)));

  const std::vector<uint8_t>& index = package_->index;
  if (offset < index.size()) {
    const size_t count =
        std::min(buffer.size(), index.size() - static_cast<size_t>(offset));
    std::memcpy(buffer.data(), index.data() + offset, count);
    bytes_read = count;
  }

  std::lock_guard lock(mutex_);
  uint64_t part_begin = index.size();
  for (size_t i = 0; i < files_.size() && bytes_read < buffer.size(); ++i) {
    const MergedPackage::Part& part = package_->parts[i];
    const uint64_t position = offset + bytes_read;
    if (position < part_begin + part.size) {
      const uint64_t within = position - part_begin;
      const size_t count = static_cast<size_t>(
          std::min<uint64_t>(buffer.size() - bytes_read, part.size - within));
      std::ifstream& file = files_[i];
      if (!file.is_open()) {
        file.open(part.path, std::ios::binary);
      }
      file.clear();
      file.seekg(static_cast<std::streamoff>(part.offset + within));
      file.read(reinterpret_cast<char*>(buffer.data() + bytes_read),
                static_cast<std::streamsize>(count));
      if (!file || file.gcount() != static_cast<std::streamsize>(count)) {
        error = "cannot read " + std::to_string(count) + " bytes of game package '" +
                part.path.string() + "'";
        return false;
      }
      bytes_read += count;
    }
    part_begin += part.size;
  }
  return true;
}

} // namespace bfbc2
