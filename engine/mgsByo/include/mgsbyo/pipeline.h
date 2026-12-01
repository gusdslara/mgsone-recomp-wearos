#pragma once

// Bring your own ROM, end to end on the player's device: from the player's
// disc to the C translation that libtcc compiles there. Nothing generated
// from the game ships in any binary; everything lands in `workDir`.

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace mgsbyo {

struct TranslateOptions {
  std::filesystem::path cue;  // disc 1
  std::optional<std::filesystem::path> disc2Cue;
  std::filesystem::path image; // empty: from the cue
  bool campaign = true;
  std::filesystem::path workDir;
  /// Progress for the "Preparando o jogo" screen: stage name, 0..1.
  std::function<void(const std::string &, float)> progress;
};

struct Translation {
  std::filesystem::path config;               // mgs.usa.native.toml
  std::filesystem::path overlayDirectory;     // the player's overlays/usa
  std::vector<std::filesystem::path> sources; // recompiled_out*.c, sorted
};

/// Extracts SLUS_005.94 from disc 1, verifies it, prepares the configuration,
/// recompiles to C and installs the decomp bridges.
Translation translateGame(const TranslateOptions &options);

/// Removes everything translateGame wrote except the overlay images the
/// runtime loads (call once the translation is compiled and sealed).
void removeIntermediates(const Translation &translation);

} // namespace mgsbyo
