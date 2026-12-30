#include "bfbc2_read_only_device.h"

#include <utility>

#include <rex/filesystem/file.h>
#include <rex/logging.h>

namespace bfbc2 {
namespace {

using rex::X_STATUS;

class OpenFile final : public rex::filesystem::File {
 public:
  OpenFile(uint32_t access, rex::filesystem::Entry* entry,
           const ReadOnlyFile& file)
      : File(access, entry), file_(file), read_(file.open()) {}

  void Destroy() override { delete this; }

  X_STATUS ReadSync(std::span<uint8_t> buffer, size_t offset,
                    size_t* bytes_read) override {
    if (bytes_read) {
      *bytes_read = 0;
    }
    if (!(file_access_ & (rex::filesystem::FileAccess::kGenericRead |
                          rex::filesystem::FileAccess::kFileReadData))) {
      return X_STATUS_ACCESS_DENIED;
    }
    if (buffer.empty()) {
      return X_STATUS_SUCCESS;
    }
    if (offset >= file_.size) {
      return X_STATUS_END_OF_FILE;
    }
    size_t count = 0;
    std::string error;
    if (!read_(buffer, offset, count, error)) {
      REXLOG_ERROR("Cannot read '{}': {}", file_.name, error);
      return X_STATUS_UNSUCCESSFUL;
    }
    if (bytes_read) {
      *bytes_read = count;
    }
    return X_STATUS_SUCCESS;
  }

  X_STATUS WriteSync(std::span<const uint8_t>, size_t,
                     size_t* bytes_written) override {
    if (bytes_written) {
      *bytes_written = 0;
    }
    return X_STATUS_ACCESS_DENIED;
  }

 private:
  const ReadOnlyFile& file_;
  ReadOnlyFile::ReadFunction read_;
};

class FileEntry final : public rex::filesystem::Entry {
 public:
  FileEntry(rex::filesystem::Device* device, rex::filesystem::Entry* parent,
            const ReadOnlyFile& file)
      : Entry(device, parent, file.name), file_(file) {
    attributes_ = rex::filesystem::kFileAttributeNormal |
                  rex::filesystem::kFileAttributeReadOnly;
    size_ = static_cast<size_t>(file.size);
    allocation_size_ = size_;
  }

  X_STATUS Open(uint32_t desired_access,
                rex::filesystem::File** out_file) override {
    if (desired_access & (rex::filesystem::FileAccess::kGenericWrite |
                          rex::filesystem::FileAccess::kGenericAll |
                          rex::filesystem::FileAccess::kFileWriteData |
                          rex::filesystem::FileAccess::kFileAppendData)) {
      return X_STATUS_ACCESS_DENIED;
    }
    *out_file = new OpenFile(desired_access, this, file_);
    return X_STATUS_SUCCESS;
  }

 private:
  const ReadOnlyFile& file_;
};

class RootEntry final : public rex::filesystem::Entry {
 public:
  RootEntry(rex::filesystem::Device* device,
            const std::vector<ReadOnlyFile>& files)
      : Entry(device, nullptr, "") {
    attributes_ = rex::filesystem::kFileAttributeDirectory;
    for (const ReadOnlyFile& file : files) {
      children_.push_back(std::make_unique<FileEntry>(device, this, file));
    }
  }

  X_STATUS Open(uint32_t, rex::filesystem::File**) override {
    return X_STATUS_ACCESS_DENIED;
  }
};

}  // namespace

ReadOnlyDevice::ReadOnlyDevice(std::string_view mount_path, std::string name,
                               std::vector<ReadOnlyFile> files)
    : Device(mount_path), name_(std::move(name)), files_(std::move(files)) {}

bool ReadOnlyDevice::Initialize() {
  root_ = std::make_unique<RootEntry>(this, files_);
  return true;
}

void ReadOnlyDevice::Dump(rex::string::StringBuffer* buffer) {
  root_->Dump(buffer, 0);
}

rex::filesystem::Entry* ReadOnlyDevice::ResolvePath(std::string_view path) {
  return root_->ResolvePath(path);
}

}  // namespace bfbc2
