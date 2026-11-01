// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_gzip.h"

#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>

#define MINIZ_ENABLE_INFLATE_APIS
#define MINIZ_USE_SYSTEM_MALLOC
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include "../third_party/rexglue-sdk/thirdparty/sdl3/src/video/miniz.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace bfbc2 {
namespace {

constexpr uint8_t kGzipFlagHeaderCrc = 1U << 1;
constexpr uint8_t kGzipFlagExtra = 1U << 2;
constexpr uint8_t kGzipFlagName = 1U << 3;
constexpr uint8_t kGzipFlagComment = 1U << 4;
constexpr uint8_t kGzipReservedFlags = 0xE0;
constexpr size_t kGzipHeaderSize = 10;
constexpr size_t kGzipTrailerSize = 8;

uint16_t LoadU16LittleEndian(std::span<const uint8_t> input, size_t offset) {
  return uint16_t(input[offset]) | (uint16_t(input[offset + 1]) << 8);
}

uint32_t LoadU32LittleEndian(std::span<const uint8_t> input, size_t offset) {
  return uint32_t(input[offset]) | (uint32_t(input[offset + 1]) << 8) |
         (uint32_t(input[offset + 2]) << 16) | (uint32_t(input[offset + 3]) << 24);
}

void AppendU32LittleEndian(std::vector<uint8_t>& output, uint32_t value) {
  output.push_back(static_cast<uint8_t>(value));
  output.push_back(static_cast<uint8_t>(value >> 8));
  output.push_back(static_cast<uint8_t>(value >> 16));
  output.push_back(static_cast<uint8_t>(value >> 24));
}

bool SkipZeroTerminatedField(std::span<const uint8_t> input, size_t limit, size_t& offset,
                             std::string& error) {
  while (offset < limit && input[offset] != 0) {
    ++offset;
  }
  if (offset == limit) {
    error = "gzip header contains an unterminated field";
    return false;
  }
  ++offset;
  return true;
}

}  // namespace

bool DecompressGzip(std::span<const uint8_t> input, size_t maximum_output_size,
                    std::vector<uint8_t>& output, std::string& error) {
  output.clear();
  if (input.size() < kGzipHeaderSize + kGzipTrailerSize || input[0] != 0x1F || input[1] != 0x8B ||
      input[2] != 8) {
    error = "input is not a supported gzip stream";
    return false;
  }

  const uint8_t flags = input[3];
  if (flags & kGzipReservedFlags) {
    error = "gzip header uses reserved flags";
    return false;
  }

  const size_t trailer_offset = input.size() - kGzipTrailerSize;
  size_t compressed_offset = kGzipHeaderSize;
  if (flags & kGzipFlagExtra) {
    if (compressed_offset + 2 > trailer_offset) {
      error = "gzip extra-field length is truncated";
      return false;
    }
    const size_t extra_size = LoadU16LittleEndian(input, compressed_offset);
    compressed_offset += 2;
    if (extra_size > trailer_offset - compressed_offset) {
      error = "gzip extra field is truncated";
      return false;
    }
    compressed_offset += extra_size;
  }
  if ((flags & kGzipFlagName) &&
      !SkipZeroTerminatedField(input, trailer_offset, compressed_offset, error)) {
    return false;
  }
  if ((flags & kGzipFlagComment) &&
      !SkipZeroTerminatedField(input, trailer_offset, compressed_offset, error)) {
    return false;
  }
  if (flags & kGzipFlagHeaderCrc) {
    if (compressed_offset + 2 > trailer_offset) {
      error = "gzip header CRC is truncated";
      return false;
    }
    compressed_offset += 2;
  }
  if (compressed_offset >= trailer_offset) {
    error = "gzip stream does not contain a deflate payload";
    return false;
  }

  const uint32_t expected_crc = LoadU32LittleEndian(input, trailer_offset);
  const uint32_t expected_size = LoadU32LittleEndian(input, trailer_offset + 4);
  if (expected_size > maximum_output_size) {
    error = "gzip output exceeds the supported size";
    return false;
  }

  output.resize(expected_size);
  const size_t decompressed_size =
      tinfl_decompress_mem_to_mem(output.data(), output.size(), input.data() + compressed_offset,
                                  trailer_offset - compressed_offset, 0);
  if (decompressed_size == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED ||
      decompressed_size != expected_size) {
    output.clear();
    error = "gzip deflate payload could not be decompressed";
    return false;
  }

  const uint32_t actual_crc =
      static_cast<uint32_t>(mz_crc32(MZ_CRC32_INIT, output.data(), output.size()));
  if (actual_crc != expected_crc) {
    output.clear();
    error = "gzip payload CRC does not match";
    return false;
  }
  return true;
}

bool CompressGzip(std::span<const uint8_t> input, std::vector<uint8_t>& output,
                  std::string& error) {
  output.clear();
  if (input.size() > std::numeric_limits<uint32_t>::max()) {
    error = "gzip input exceeds the supported size";
    return false;
  }

  size_t compressed_size = 0;
  void* compressed = tdefl_compress_mem_to_heap(input.data(), input.size(), &compressed_size,
                                                TDEFL_DEFAULT_MAX_PROBES);
  if (!compressed) {
    error = "gzip deflate payload could not be compressed";
    return false;
  }

  const uint8_t header[kGzipHeaderSize] = {0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 0, 0xFF};
  output.reserve(kGzipHeaderSize + compressed_size + kGzipTrailerSize);
  output.insert(output.end(), std::begin(header), std::end(header));
  const auto* compressed_bytes = static_cast<const uint8_t*>(compressed);
  output.insert(output.end(), compressed_bytes, compressed_bytes + compressed_size);
  mz_free(compressed);

  const uint32_t crc = static_cast<uint32_t>(mz_crc32(MZ_CRC32_INIT, input.data(), input.size()));
  AppendU32LittleEndian(output, crc);
  AppendU32LittleEndian(output, static_cast<uint32_t>(input.size()));
  return true;
}

}  // namespace bfbc2
