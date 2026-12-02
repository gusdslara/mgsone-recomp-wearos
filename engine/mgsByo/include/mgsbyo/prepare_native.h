#pragma once

// Native recompiler configuration for the player's USA v1.0 disc. C++ port
// of scripts/prepare_native.py: same checks, same output text, so the device
// and the desktop pipeline translate exactly the same functions.

#include <filesystem>
#include <optional>
#include <string>

namespace mgsbyo {

inline constexpr const char *kUsaExeSha256 =
    "3342f75717c5134aec832547691c2354e67a253abfcfa9e0e823e2133bb1fc32";

struct PrepareOptions {
  std::filesystem::path exe;  // SLUS_005.94 extracted from disc 1
  std::filesystem::path cue;  // disc 1
  std::optional<std::filesystem::path> disc2Cue;
  /// Disc 1 track image. Empty: the FILE named by the cue, else the single
  /// .bin next to it.
  std::filesystem::path image;
  bool campaign = false; // every story-stage overlay, not only the boot set
  /// Receives mgs.usa.analysis.toml, mgs.usa.native.toml and overlays/usa/.
  std::filesystem::path dataDir;
  /// Tests with a synthetic disc only: skip the overlay SHA-256 identities.
  bool verifyOverlayDigests = true;
};

/// Writes the configuration and the player's overlay images; returns the
/// path of mgs.usa.native.toml. Throws std::runtime_error on any mismatch.
std::filesystem::path prepareNative(const PrepareOptions &options);

/// The track image a .cue names (first FILE line), resolved next to it.
std::filesystem::path cueImage(const std::filesystem::path &cue);

/// TOML basic string with the same escaping as Python's json.dumps.
std::string jsonQuote(const std::string &text);

} // namespace mgsbyo
