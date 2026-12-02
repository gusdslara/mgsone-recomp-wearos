#pragma once

// The player's MGS disc, read-only: ISO9660 over raw MODE2/Form1 sectors and
// the STAGE.DIR archive. C++ port of scripts/mgs_assets.py (Disc, stages,
// stage_members) with the same validation, so the device accepts exactly the
// images the desktop pipeline accepts.

#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace mgsbyo {

struct FormatError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

using Bytes = std::vector<uint8_t>;

struct DiscFile {
  uint32_t lba = 0;
  uint32_t size = 0;
};

class Disc {
public:
  explicit Disc(std::filesystem::path image) : path_(std::move(image)) {}
  /// User data of `size` bytes starting at sector `lba`.
  Bytes read(int64_t lba, int64_t size) const;
  /// Every file, keyed by absolute path without the ";1" version ("/MGS/STAGE.DIR").
  std::map<std::string, DiscFile> files() const;
  const std::filesystem::path &path() const { return path_; }

private:
  std::filesystem::path path_;
};

struct Stage {
  std::string name;
  size_t offset = 0; // within the archive
  std::span<const uint8_t> data;
};

struct StageMember {
  size_t configIndex = 0;
  uint16_t id = 0;
  char extension = 0;
  char mode = 0;
  size_t offset = 0;
  std::span<const uint8_t> payload;
};

/// Stages of a STAGE.DIR archive, in table order. Spans point into `archive`.
std::vector<Stage> stages(std::span<const uint8_t> archive);
/// Resources of one stage, in configuration order. Spans point into `stage`.
std::vector<StageMember> stageMembers(std::span<const uint8_t> stage);

/// The first `.b` (code overlay) member of the named stage.
std::span<const uint8_t> stageOverlay(std::span<const uint8_t> archive,
                                      const std::string &name);

Bytes readFile(const std::filesystem::path &path);
void writeFile(const std::filesystem::path &path, std::span<const uint8_t> data);
void writeFile(const std::filesystem::path &path, const std::string &text);

} // namespace mgsbyo
