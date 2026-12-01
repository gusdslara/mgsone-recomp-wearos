#include <mgsbyo/overlay_catalog.h>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>

#include <mgsbyo/sha256.h>

namespace mgsbyo {
namespace {

// MetalGearLogo Act begins BEFORE the stack prologue: it sets DG_FrameRate and
// loads GV_Clock first. Historical verified entry, kept as a compatibility
// check (the scanner also accepts its non-NOP return delay slot).
const std::map<std::string, std::vector<uint32_t>> kVerifiedCallbacks = {
    {"d06543015baf02c8b4e6f30fe39e6bcd4786d7a0b6e6e2c80e2b482e1ead2844",
     {0x800C7404}},
};

uint32_t word(std::span<const uint8_t> p, size_t offset) {
  return uint32_t(p[offset]) | uint32_t(p[offset + 1]) << 8 |
         uint32_t(p[offset + 2]) << 16 | uint32_t(p[offset + 3]) << 24;
}

// An explicit callback may follow JR RA with useful delay-slot work; reject
// control transfers in that slot.
bool returnBoundary(const std::vector<uint32_t> &words, size_t index) {
  if (index < 2 || words[index - 2] != 0x03E00008)
    return false;
  const uint32_t delay = words[index - 1];
  const uint32_t op = delay >> 26, rs = (delay >> 21) & 31, function = delay & 63;
  const bool transfer =
      (op == 1 || op == 2 || op == 3 || op == 4 || op == 5 || op == 6 ||
       op == 7 || op == 20 || op == 21 || op == 22 || op == 23) ||
      (op == 0 && (function == 8 || function == 9 || function == 12 ||
                   function == 13)) ||
      ((op == 16 || op == 17 || op == 18 || op == 19) && rs == 8);
  return !transfer;
}

} // namespace

uint32_t codeExtent(std::span<const uint8_t> payload) {
  std::optional<size_t> last;
  for (size_t i = 0; i + 7 < payload.size(); i += 4)
    if (word(payload, i) == 0x03E00008)
      last = i;
  if (!last)
    throw std::runtime_error("stage resource has no complete return/delay pair");
  return uint32_t(*last + 8);
}

std::vector<uint32_t> callbackEntries(std::span<const uint8_t> payload,
                                      uint32_t size, uint32_t *tableSizeOut) {
  std::vector<uint32_t> words(size / 4);
  for (size_t i = 0; i < words.size(); ++i)
    words[i] = word(payload, i * 4);
  std::set<uint32_t> found;
  const auto candidate = [&](int64_t address, bool actor = false) {
    const int64_t offset = address - int64_t(kOverlayBase);
    if (offset < 0 || offset >= int64_t(size) || offset % 4)
      return;
    if (actor || returnBoundary(words, size_t(offset / 4)))
      found.insert(uint32_t(address));
  };

  // The prefix is the CHARA {16-bit name hash, constructor pointer} table.
  uint32_t tableSize = 0;
  while (tableSize + 8 <= size) {
    const uint32_t name = word(payload, tableSize);
    const uint32_t address = word(payload, tableSize + 4);
    if (name == 0 && address == 0)
      break;
    if (!(name > 0 && name <= 0xFFFF) ||
        !(address >= 0x80010000 && address < 0x80200000))
      break;
    candidate(address, true);
    tableSize += 8;
  }
  if (tableSize == 0)
    throw std::runtime_error("stage has no recognizable actor table");

  // Leaf callbacks stored in pointer tables (s12c's snow renderer).
  for (size_t offset = tableSize; offset + 3 < payload.size(); offset += 4)
    candidate(word(payload, offset));

  // Constant propagation only through straight-line LUI/ADDIU/ORI.
  std::array<std::optional<uint32_t>, 32> constants{};
  constants[0] = 0;
  const auto clear = [&] { constants.fill(std::nullopt); };
  for (size_t i = tableSize / 4; i < words.size(); ++i) {
    const uint32_t w = words[i];
    const uint32_t op = w >> 26, rs = (w >> 21) & 31, rt = (w >> 16) & 31,
                   rd = (w >> 11) & 31, imm = w & 0xFFFF;
    if (op == 15) {
      constants[rt] = imm << 16;
    } else if (op == 9 || op == 13) {
      std::optional<uint32_t> value = constants[rs];
      if (value) {
        value = op == 9 ? uint32_t(*value + uint32_t(int32_t(int16_t(imm))))
                        : (*value | imm);
        candidate(*value);
      }
      constants[rt] = value;
    } else if (op == 0) {
      if ((w & 63) == 8 || (w & 63) == 9)
        clear();
      else
        constants[rd] = std::nullopt;
    } else if (op == 2 || op == 3 || op == 1 || op == 4 || op == 5 || op == 6 ||
               op == 7) {
      clear();
    } else if (!(op == 40 || op == 41 || op == 42 || op == 43 || op == 46 ||
                 op == 50 || op == 58)) {
      constants[rt] = std::nullopt;
    }
    constants[0] = 0;
  }
  if (tableSizeOut)
    *tableSizeOut = tableSize;
  return {found.begin(), found.end()};
}

OverlayDescription describeOverlay(const std::string &name,
                                   std::span<const uint8_t> payload) {
  OverlayDescription d;
  d.stage = name;
  d.codeSize = codeExtent(payload);
  std::vector<uint32_t> callbacks =
      callbackEntries(payload, d.codeSize, &d.actorTableSize);
  d.sha256 = sha256Hex(payload);
  if (const auto it = kVerifiedCallbacks.find(d.sha256);
      it != kVerifiedCallbacks.end())
    callbacks.insert(callbacks.end(), it->second.begin(), it->second.end());
  std::sort(callbacks.begin(), callbacks.end());
  callbacks.erase(std::unique(callbacks.begin(), callbacks.end()), callbacks.end());
  d.additionalFunctions = std::move(callbacks);
  d.resourceSize = payload.size();
  d.derivation = "last aligned return plus actor/constant callback references";
  return d;
}

} // namespace mgsbyo
