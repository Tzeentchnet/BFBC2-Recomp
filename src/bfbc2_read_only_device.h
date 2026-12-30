#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <rex/filesystem/device.h>
#include <rex/filesystem/entry.h>

namespace bfbc2 {

// A file for a ReadOnlyDevice that need not exist on disk.
struct ReadOnlyFile {
  // Fills the buffer, or as much of it as the file has from offset on.
  using ReadFunction =
      std::function<bool(std::span<uint8_t> buffer, uint64_t offset,
                         size_t& bytes_read, std::string& error)>;

  std::string name;
  uint64_t size = 0;
  // Called each time the game opens the file.
  std::function<ReadFunction()> open;
};

// A device with the given files in its root folder.
class ReadOnlyDevice final : public rex::filesystem::Device {
 public:
  ReadOnlyDevice(std::string_view mount_path, std::string name,
                 std::vector<ReadOnlyFile> files);

  bool Initialize() override;
  void Dump(rex::string::StringBuffer* buffer) override;
  rex::filesystem::Entry* ResolvePath(std::string_view path) override;
  const std::string& name() const override { return name_; }
  uint32_t attributes() const override { return 0; }
  uint32_t component_name_max_length() const override { return 255; }
  uint32_t total_allocation_units() const override { return 128 * 1024; }
  uint32_t available_allocation_units() const override { return 128 * 1024; }
  uint32_t sectors_per_allocation_unit() const override { return 1; }
  uint32_t bytes_per_sector() const override { return 0x200; }

 private:
  std::string name_;
  std::vector<ReadOnlyFile> files_;
  std::unique_ptr<rex::filesystem::Entry> root_;
};

}  // namespace bfbc2
