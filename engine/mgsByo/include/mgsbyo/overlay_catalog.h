#pragma once

// Stage code extents and callback entries discovered from the player's own
// .b resources. C++ port of scripts/mgs_overlay_catalog.py: compilation
// coverage, not gameplay validation.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace mgsbyo {

inline constexpr uint32_t kOverlayBase = 0x800C5968;

struct OverlayDescription {
  std::string stage;
  std::string sha256;
  size_t resourceSize = 0;
  uint32_t codeSize = 0;
  uint32_t actorTableSize = 0;
  std::vector<uint32_t> additionalFunctions;
  std::string derivation;
  // Filled in by the campaign preparation.
  int identitySize = -1; // -1: not part of the report
  std::vector<uint32_t> additionalIdentityOffsets;
};

/// Offset just past the last aligned JR RA + delay slot (the text end).
uint32_t codeExtent(std::span<const uint8_t> payload);
/// Callback entries and the actor table size of the first `size` code bytes.
std::vector<uint32_t> callbackEntries(std::span<const uint8_t> payload,
                                      uint32_t size, uint32_t *tableSize);
OverlayDescription describeOverlay(const std::string &name,
                                   std::span<const uint8_t> payload);

} // namespace mgsbyo
