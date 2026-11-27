// Persistent translated-SPIR-V cache (.vkspv).
//
// This is the format layer for Phase 2.1. It stores the translated SPIR-V
// produced by the Xenos shader translator, keyed by ucode hash plus shader
// modification. The pipeline cache can use it to skip re-translation on a
// warm start and to compare a cached module before publication.
//
// The format is deliberately boring:
//   - a small header with a magic, version, translator fingerprint, record
//     count, payload size, and a hash over the records;
//   - one fixed-size metadata record per shader plus the SPIR-V word count;
//   - a per-record hash over the metadata and a file hash over every record.
//
// The fingerprint is supplied by the caller. It must cover the translator and
// every setting that can change the translation; the cache treats a mismatch as
// "start a new file" rather than trying to reinterpret old entries.
//
// This is not a security boundary. The hashes are corruption detectors, not
// authentication; callers still validate the SPIR-V and the translation.

#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace borderlands::spirv_cache {

constexpr std::array<char, 4> kMagic = {'V', 'P', 'S', 'V'};
constexpr uint16_t kVersion = 1;
constexpr uint64_t kMaxFileBytes = 64u * 1024u * 1024u;
constexpr uint64_t kHashOffset = 0xcbf29ce484222325ull;
constexpr uint32_t kMaxRecords = 1000000u;
constexpr uint32_t kMaxRecordBytes = 16u * 1024u * 1024u;
constexpr size_t kHeaderBytes = 56;
constexpr size_t kRecordMetadataBytes = 60;
constexpr size_t kRecordHashOffset = 60;
constexpr size_t kTextureBindingsOffset = 52;
constexpr size_t kSamplerBindingsOffset = 56;
constexpr size_t kRecordBytes = 68;

struct Header {
  std::array<char, 4> magic = kMagic;
  uint16_t version = kVersion;
  uint8_t flags = 0;
  uint8_t reserved[7]{};
  uint64_t fingerprint = 0;
  uint64_t record_count = 0;
  uint64_t payload_bytes = 0;
  uint64_t file_hash = 0;
  uint64_t header_hash = 0;
};

struct Entry {
  uint64_t ucode_hash = 0;
  uint64_t modification_hash = 0;
  uint64_t binding_mask = 0;
  bool valid = true;
  std::vector<uint32_t> spirv;
  // Raw bytes of SpirvShader::TextureBinding / SpirvShader::SamplerBinding.
  // The cache must restore these bindings before creating the shader module.
  std::vector<uint8_t> texture_bindings;
  std::vector<uint8_t> sampler_bindings;
};

enum class Status {
  kOk,
  kIoError,
  kInvalidMagic,
  kInvalidVersion,
  kHeaderHashMismatch,
  kFingerprintMismatch,
  kTooManyRecords,
  kTooLargeFile,
  kTooLargeRecord,
  kCorruptRecord,
  kDuplicateRecord,
  kTruncated,
  kUnexpectedSize,
  kInvalidSpirv,
};

inline std::string ToString(Status status) {
  switch (status) {
    case Status::kOk: return "ok";
    case Status::kIoError: return "io error";
    case Status::kInvalidMagic: return "invalid magic";
    case Status::kInvalidVersion: return "invalid version";
    case Status::kHeaderHashMismatch: return "header hash mismatch";
    case Status::kFingerprintMismatch: return "fingerprint mismatch";
    case Status::kTooManyRecords: return "too many records";
    case Status::kTooLargeFile: return "file too large";
    case Status::kTooLargeRecord: return "record too large";
    case Status::kCorruptRecord: return "corrupt record";
    case Status::kDuplicateRecord: return "duplicate record";
    case Status::kTruncated: return "truncated";
    case Status::kUnexpectedSize: return "unexpected size";
    case Status::kInvalidSpirv: return "invalid SPIR-V size";
  }
  return "unknown status";
}

namespace detail {

inline uint64_t HashBytes(const void* data, size_t size) {
  uint64_t hash = 0xcbf29ce484222325ull;
  const auto* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) {
    hash ^= bytes[i];
    hash *= 0x100000001b3ull;
  }
  return hash;
}

inline uint64_t HashBytes(const std::vector<uint8_t>& data) {
  return HashBytes(data.data(), data.size());
}

inline void PutU8(uint8_t* dst, uint8_t value) { *dst = value; }

inline uint8_t GetU8(const uint8_t* src) { return *src; }

inline void PutU16(uint8_t* dst, uint16_t value) {
  std::memcpy(dst, &value, sizeof(value));
}

inline uint16_t GetU16(const uint8_t* src) {
  uint16_t value = 0;
  std::memcpy(&value, src, sizeof(value));
  return value;
}

inline void PutU32(uint8_t* dst, uint32_t value) {
  std::memcpy(dst, &value, sizeof(value));
}

inline uint32_t GetU32(const uint8_t* src) {
  uint32_t value = 0;
  std::memcpy(&value, src, sizeof(value));
  return value;
}

inline void PutU64(uint8_t* dst, uint64_t value) {
  std::memcpy(dst, &value, sizeof(value));
}

inline uint64_t GetU64(const uint8_t* src) {
  uint64_t value = 0;
  std::memcpy(&value, src, sizeof(value));
  return value;
}

}  // namespace detail

inline std::vector<uint8_t> PackHeader(const Header& header) {
  std::vector<uint8_t> out(kHeaderBytes, 0);
  std::memcpy(out.data(), header.magic.data(), header.magic.size());
  detail::PutU16(out.data() + 4, header.version);
  detail::PutU8(out.data() + 6, header.flags);
  detail::PutU64(out.data() + 14, header.fingerprint);
  detail::PutU64(out.data() + 22, header.record_count);
  detail::PutU64(out.data() + 30, header.payload_bytes);
  detail::PutU64(out.data() + 38, header.file_hash);
  detail::PutU64(out.data() + 46, header.header_hash);
  return out;
}

inline std::vector<uint8_t> PackHeaderWithHash(Header header) {
  // The header hash covers the first 46 bytes, so it does not depend on the
  // header hash field itself. Compute it from a zeroed copy and repack.
  header.header_hash = detail::HashBytes(PackHeader(header).data(), 46);
  return PackHeader(header);
}

inline Header UnpackHeader(const std::vector<uint8_t>& bytes) {
  Header header;
  if (bytes.size() < kHeaderBytes) {
    return header;
  }
  std::memcpy(header.magic.data(), bytes.data(), header.magic.size());
  header.version = detail::GetU16(bytes.data() + 4);
  header.flags = detail::GetU8(bytes.data() + 6);
  header.fingerprint = detail::GetU64(bytes.data() + 14);
  header.record_count = detail::GetU64(bytes.data() + 22);
  header.payload_bytes = detail::GetU64(bytes.data() + 30);
  header.file_hash = detail::GetU64(bytes.data() + 38);
  header.header_hash = detail::GetU64(bytes.data() + 46);
  return header;
}

inline std::vector<uint8_t> PackRecord(const Entry& entry, uint64_t* record_hash) {
  std::array<uint8_t, kRecordBytes> metadata{};
  detail::PutU64(metadata.data(), entry.ucode_hash);
  detail::PutU64(metadata.data() + 8, entry.modification_hash);
  detail::PutU32(metadata.data() + 16,
                 static_cast<uint32_t>(entry.spirv.size() * sizeof(uint32_t)));
  detail::PutU64(metadata.data() + 20, entry.binding_mask);
  metadata[28] = entry.valid ? 1 : 0;
  detail::PutU32(metadata.data() + kTextureBindingsOffset,
                 static_cast<uint32_t>(entry.texture_bindings.size()));
  detail::PutU32(metadata.data() + kSamplerBindingsOffset,
                 static_cast<uint32_t>(entry.sampler_bindings.size()));
  *record_hash = detail::HashBytes(metadata.data(), kRecordMetadataBytes);
  detail::PutU64(metadata.data() + kRecordHashOffset, *record_hash);

  std::vector<uint8_t> out(metadata.begin(), metadata.end());
  out.insert(out.end(), entry.texture_bindings.begin(), entry.texture_bindings.end());
  out.insert(out.end(), entry.sampler_bindings.begin(), entry.sampler_bindings.end());
  for (uint32_t dword : entry.spirv) {
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&dword);
    out.insert(out.end(), bytes, bytes + sizeof(uint32_t));
  }
  return out;
}

// Serializes the entries to the on-disk layout. The record hash covers the
// 60-byte metadata; the file hash covers every record byte, including the
// SPIR-V payload. The header hash covers the first 46 header bytes (everything
// except the header hash itself).
inline std::vector<uint8_t> Serialize(const std::vector<Entry>& entries, uint64_t fingerprint,
                                      Status* status) {
  *status = Status::kOk;
  if (entries.size() > kMaxRecords) {
    *status = Status::kTooManyRecords;
    return {};
  }

  std::set<std::pair<uint64_t, uint64_t>> seen;
  std::vector<uint8_t> payload;
  for (const Entry& entry : entries) {
    if (!seen.insert({entry.ucode_hash, entry.modification_hash}).second) {
      *status = Status::kDuplicateRecord;
      return {};
    }
    const size_t spirv_bytes = entry.spirv.size() * sizeof(uint32_t);
    if (spirv_bytes > kMaxRecordBytes - kRecordBytes ||
        entry.spirv.size() > (kMaxRecordBytes - kRecordBytes) / sizeof(uint32_t)) {
      *status = Status::kTooLargeRecord;
      return {};
    }
    uint64_t record_hash = 0;
    std::vector<uint8_t> record = PackRecord(entry, &record_hash);
    if (record.size() > kMaxRecordBytes) {
      *status = Status::kTooLargeRecord;
      return {};
    }
    payload.insert(payload.end(), record.begin(), record.end());
  }

  if (payload.size() > kMaxFileBytes) {
    *status = Status::kTooLargeFile;
    return {};
  }

  Header header;
  header.fingerprint = fingerprint;
  header.record_count = entries.size();
  header.payload_bytes = payload.size();
  header.file_hash = detail::HashBytes(payload);
  const std::vector<uint8_t> header_bytes = PackHeaderWithHash(header);

  std::vector<uint8_t> out;
  out.reserve(kHeaderBytes + payload.size());
  out.insert(out.end(), header_bytes.begin(), header_bytes.end());
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

struct DeserializeResult {
  Status status = Status::kOk;
  std::vector<Entry> entries;
  // Populated only when status == kOk. The caller uses it to restore the
  // counters used for appending to an existing cache file.
  Header header;
  std::string error;
};

inline DeserializeResult Deserialize(const std::vector<uint8_t>& bytes, uint64_t fingerprint) {
  DeserializeResult result;
  if (bytes.size() < kHeaderBytes) {
    result.status = Status::kTruncated;
    result.error = "file shorter than header";
    return result;
  }

  const Header header = UnpackHeader(bytes);
  if (std::memcmp(header.magic.data(), kMagic.data(), kMagic.size()) != 0) {
    result.status = Status::kInvalidMagic;
    result.error = "bad magic";
    return result;
  }
  if (header.version != kVersion) {
    result.status = Status::kInvalidVersion;
    result.error = "bad version";
    return result;
  }
  if (detail::HashBytes(bytes.data(), 46) != header.header_hash) {
    result.status = Status::kHeaderHashMismatch;
    result.error = "header hash mismatch";
    return result;
  }
  if (header.fingerprint != fingerprint) {
    result.status = Status::kFingerprintMismatch;
    result.error = "fingerprint mismatch";
    return result;
  }
  if (header.record_count > kMaxRecords) {
    result.status = Status::kTooManyRecords;
    result.error = "record count above cap";
    return result;
  }
  if (bytes.size() > kMaxFileBytes) {
    result.status = Status::kTooLargeFile;
    result.error = "file above cap";
    return result;
  }
  if (header.payload_bytes > bytes.size() - kHeaderBytes ||
      header.payload_bytes != bytes.size() - kHeaderBytes) {
    result.status = Status::kUnexpectedSize;
    result.error = "payload size does not match header";
    return result;
  }

  const uint8_t* record = bytes.data() + kHeaderBytes;
  const uint8_t* end = record + static_cast<ptrdiff_t>(header.payload_bytes);
  std::vector<uint8_t> all_records;
  all_records.reserve(header.payload_bytes);
  for (uint64_t i = 0; i < header.record_count; ++i) {
    const size_t remaining = static_cast<size_t>(end - record);
    if (remaining < kRecordBytes) {
      result.status = Status::kTruncated;
      result.error = "record truncated";
      return result;
    }
    const uint8_t* metadata = record;
    const uint64_t ucode_hash = detail::GetU64(metadata);
    const uint64_t modification_hash = detail::GetU64(metadata + 8);
    const uint32_t spirv_size = detail::GetU32(metadata + 16);
    const uint64_t binding_mask = detail::GetU64(metadata + 20);
    const bool valid = metadata[28] != 0;
    const uint64_t record_hash = detail::GetU64(metadata + kRecordHashOffset);
    const uint32_t texture_size = detail::GetU32(metadata + kTextureBindingsOffset);
    const uint32_t sampler_size = detail::GetU32(metadata + kSamplerBindingsOffset);
    if (record_hash != detail::HashBytes(metadata, kRecordMetadataBytes)) {
      result.status = Status::kCorruptRecord;
      result.error = "record hash mismatch";
      return result;
    }
    if (spirv_size > kMaxRecordBytes - kRecordBytes ||
        texture_size > kMaxRecordBytes - kRecordBytes ||
        sampler_size > kMaxRecordBytes - kRecordBytes) {
      result.status = Status::kTooLargeRecord;
      result.error = "record size above cap";
      return result;
    }
    if (remaining < kRecordBytes + spirv_size + texture_size + sampler_size) {
      result.status = Status::kTruncated;
      result.error = "record truncated";
      return result;
    }
    if (spirv_size % sizeof(uint32_t) != 0) {
      result.status = Status::kInvalidSpirv;
      result.error = "SPIR-V size not 4-byte aligned";
      return result;
    }

    Entry entry;
    entry.ucode_hash = ucode_hash;
    entry.modification_hash = modification_hash;
    entry.binding_mask = binding_mask;
    entry.valid = valid;
    entry.texture_bindings.resize(texture_size);
    std::memcpy(entry.texture_bindings.data(), record + kRecordBytes, texture_size);
    entry.sampler_bindings.resize(sampler_size);
    std::memcpy(entry.sampler_bindings.data(),
                record + kRecordBytes + texture_size, sampler_size);
    entry.spirv.resize(spirv_size / sizeof(uint32_t));
    std::memcpy(entry.spirv.data(),
                record + kRecordBytes + texture_size + sampler_size, spirv_size);

    for (const Entry& existing : result.entries) {
      if (existing.ucode_hash == entry.ucode_hash &&
          existing.modification_hash == entry.modification_hash) {
        result.status = Status::kDuplicateRecord;
        result.error = "duplicate shader entry";
        return result;
      }
    }
    result.entries.push_back(std::move(entry));
    all_records.insert(all_records.end(), record,
                       record + kRecordBytes + texture_size + sampler_size + spirv_size);
    record += kRecordBytes + texture_size + sampler_size + spirv_size;
  }

  if (record != end) {
    result.status = Status::kUnexpectedSize;
    result.error = "trailing bytes after payload";
    return result;
  }
  if (detail::HashBytes(all_records) != header.file_hash) {
    result.status = Status::kCorruptRecord;
    result.error = "file hash mismatch";
    return result;
  }
  result.header = header;
  return result;
}

// Writes a temp file next to the destination, then renames it into place. A
// failure at any step leaves the old file untouched and removes the temp file.
inline Status Save(const std::filesystem::path& path, const std::vector<Entry>& entries,
                   uint64_t fingerprint, std::string* error) {
  Status status = Status::kOk;
  std::vector<uint8_t> bytes = Serialize(entries, fingerprint, &status);
  if (status != Status::kOk) {
    if (error) *error = ToString(status);
    return status;
  }

  const std::filesystem::path temp = std::filesystem::path(path.string() + ".tmp");
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error) *error = "cannot open temp file";
      return Status::kIoError;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) {
      std::error_code remove_ec;
      std::filesystem::remove(temp, remove_ec);
      if (error) *error = "cannot write temp file";
      return Status::kIoError;
    }
  }

  std::error_code rename_ec;
  std::filesystem::rename(temp, path, rename_ec);
  if (rename_ec) {
    std::error_code remove_ec;
    std::filesystem::remove(temp, remove_ec);
    if (error) *error = "cannot rename temp file";
    return Status::kIoError;
  }
  return Status::kOk;
}

inline Status Load(const std::filesystem::path& path, uint64_t fingerprint,
                   std::vector<Entry>* entries, std::string* error) {
  std::error_code size_ec;
  const uintmax_t size = std::filesystem::file_size(path, size_ec);
  if (size_ec) {
    if (error) *error = "cannot stat file";
    return Status::kIoError;
  }
  if (size > kMaxFileBytes) {
    if (error) *error = "file above cap";
    return Status::kTooLargeFile;
  }

  std::ifstream in(path, std::ios::binary);
  if (!in) {
    if (error) *error = "cannot open file";
    return Status::kIoError;
  }
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                             std::istreambuf_iterator<char>());
  in.close();
  if (in.bad()) {
    if (error) *error = "read error";
    return Status::kIoError;
  }

  const DeserializeResult result = Deserialize(bytes, fingerprint);
  if (result.status != Status::kOk) {
    if (error) *error = result.error;
    return result.status;
  }
  *entries = std::move(result.entries);
  return Status::kOk;
}

}  // namespace borderlands::spirv_cache