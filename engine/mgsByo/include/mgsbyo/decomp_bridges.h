#pragma once

// Binds the hand-written decomp modules and runtime services at verified USA
// function boundaries of the generated translation. C++ port of
// scripts/install_decomp_bridges.py: original bodies stay available for
// unported behavior and savestate continuations; nothing is identified
// heuristically.

#include <cstdint>
#include <filesystem>
#include <span>

namespace mgsbyo {

struct BridgeOptions {
  /// Holds recompiled_out*.cpp / recompiled_out*.c (edited in place).
  std::filesystem::path directory;
  std::filesystem::path executable; // the player's SLUS_005.94
  /// change.bin; empty: overlayDirectory / "change.bin".
  std::filesystem::path changeOverlay;
  /// The player's overlays/usa/ written by prepareNative.
  std::filesystem::path overlayDirectory;
};

/// Validates every boundary before writing; returns the number of changed files.
int installDecompBridges(const BridgeOptions &options);

/// Checks the retail DecDCTin SDK routine at `entry` of a stage overlay.
void validateDctIn(std::span<const uint8_t> overlay, uint32_t entry);

} // namespace mgsbyo
