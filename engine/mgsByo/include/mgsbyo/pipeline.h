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

/// Removes everything translateGame wrote: the executable copy, the
/// configuration, the player's overlay images and the C sources (call once
/// the translation is compiled and sealed; the runtime reads none of them).
void removeIntermediates(const Translation &translation);

/// Identity of a translation in the sealed cache: the verified executable,
/// the options and the translator build (MGS_BYO_TRANSLATOR_ID).
std::string translationIdentity(const std::string &exeSha256, bool campaign);

/// SHA-256 of SLUS_005.94 read from disc 1 (cheap: ~600 KB).
std::string discExecutableDigest(const std::filesystem::path &image);

struct PreparedGame {
  std::filesystem::path cacheDir;
  std::string identity;
  bool compiledNow = false; // false: a valid sealed cache was reused
};

/// Makes sure `cacheDir` holds the sealed translation of this disc. Reuses
/// a valid seal; otherwise translates in options.workDir, compiles every
/// unit with libtcc (progress stage "compile"), seals the objects and
/// removes the intermediates. Throws std::runtime_error on failure, leaving
/// neither a partial cache nor intermediates behind.
PreparedGame prepareGame(const TranslateOptions &options,
                         const std::filesystem::path &cacheDir);

} // namespace mgsbyo
