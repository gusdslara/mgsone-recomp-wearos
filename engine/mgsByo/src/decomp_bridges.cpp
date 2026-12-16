#include <mgsbyo/decomp_bridges.h>

#include <algorithm>
#include <fmt/format.h>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <mgsbyo/disc.h>
#include <mgsbyo/overlay_catalog.h>
#include <mgsbyo/prepare_native.h>
#include <mgsbyo/sha256.h>

namespace mgsbyo {
namespace fs = std::filesystem;
namespace {

[[noreturn]] void fail(const std::string &message) {
  throw std::runtime_error(message);
}

constexpr uint32_t kEntries[] = {0x8001E254, 0x8001E2E8, 0x8001E310, 0x8001E378};
constexpr uint32_t kDiscEntries[] = {0x800C699C, 0x800C63A0, 0x800C5FD0,
                                     0x800C76A0, 0x800C6E18, 0x800C7324};
constexpr const char *kChangeSha256 =
    "d06543015baf02c8b4e6f30fe39e6bcd4786d7a0b6e6e2c80e2b482e1ead2844";

// Retail DecDCTin returns after a synchronous host DMA has produced its
// pixels. Yield at its existing portable return label so the already completed
// output IRQ chain reaches Movie before its non-volatile completion check.
// Order of the Python dict (the edit order).
const std::vector<std::pair<const char *, uint32_t>> kMovieDmaEntries = {
    {"d18a", 0x800DC554},  {"roll", 0x800CB740},   {"s04b", 0x800E1020},
    {"s04c", 0x800DD3D0},  {"s08b", 0x800E5E60},   {"s12a", 0x800DEF64},
    {"s04br", 0x800E1020}, {"s08br", 0x800E5E58},  {"ending", 0x800CE960},
};

constexpr uint32_t kDctInWords[31] = {
    0x27bdffe8, 0x30a20001, 0x10400006, 0xafbf0010, 0x3c03f7ff, 0x8c820000,
    0x3463ffff, 0,          0x00431024, 0x8c820000, 0x3c030800, 0x00431025,
    0xac820000, 0x30a20002, 0x10400004, 0x3c030200, 0x8c820000, 0,
    0x00431025, 0x3c03fdff, 0x8c820000, 0x3463ffff, 0x00431024, 0xac820000,
    0x94850000, 0,          0,          0x8fbf0010, 0x27bd0018, 0x03e00008,
    0};

uint32_t word(std::span<const uint8_t> p, size_t offset) {
  return uint32_t(p[offset]) | uint32_t(p[offset + 1]) << 8 |
         uint32_t(p[offset + 2]) << 16 | uint32_t(p[offset + 3]) << 24;
}

std::string text(const Bytes &bytes) { return {bytes.begin(), bytes.end()}; }

class Sources {
public:
  explicit Sources(const fs::path &directory) {
    // C++ host translation or the C one for the device (same function text).
    std::vector<fs::path> paths;
    for (const char *extension : {".cpp", ".c"})
      for (const auto &entry : fs::directory_iterator(directory)) {
        const auto name = entry.path().filename().string();
        if (entry.is_regular_file() && name.starts_with("recompiled_out") &&
            entry.path().extension() == extension)
          paths.push_back(entry.path());
      }
    for (const auto &path : paths)
      original_[path] = text(readFile(path));
  }

  std::vector<fs::path> owners(const std::string &needle) const {
    std::vector<fs::path> out;
    for (const auto &[path, source] : original_)
      if (source.find(needle) != std::string::npos)
        out.push_back(path);
    return out;
  }

  const std::string &current(const fs::path &path) const {
    const auto it = edits_.find(path);
    return it != edits_.end() ? it->second : original_.at(path);
  }
  const std::string &original(const fs::path &path) const { return original_.at(path); }
  void set(const fs::path &path, std::string source) { edits_[path] = std::move(source); }

  int write() const {
    for (const auto &[path, source] : edits_)
      writeFile(path, source);
    return int(edits_.size());
  }

private:
  std::map<fs::path, std::string> original_;
  std::map<fs::path, std::string> edits_;
};

std::string insertedAfter(std::string source, const std::string &marker,
                          const std::string &hook) {
  const size_t at = source.find(marker);
  source.insert(at + marker.size(), hook);
  return source;
}

} // namespace

void validateDctIn(std::span<const uint8_t> data, uint32_t entry) {
  const int64_t offset = int64_t(entry) - int64_t(kOverlayBase);
  if (offset < 0 || offset + 124 > int64_t(data.size()))
    fail("DecDCTin SDK boundary outside overlay");
  for (int index = 0; index < 31; ++index) {
    const uint32_t actual = word(data, size_t(offset) + size_t(index) * 4);
    uint32_t expected = kDctInWords[index];
    if (index == 7 || index == 17) {
      expected = 0x08000000 | (((entry + (index == 7 ? 0x30 : 0x5c)) >> 2) & 0x3ffffff);
    } else if (index == 25) {
      const uint32_t target = 0x80000000 | ((actual & 0x3ffffff) << 2);
      if (actual >> 26 != 3 || !(target >= kOverlayBase &&
                                  target < kOverlayBase + data.size()))
        fail("DecDCTin DMA helper outside overlay");
      continue;
    }
    if (actual != expected)
      fail("DecDCTin SDK instruction identity mismatch");
  }
}

int installDecompBridges(const BridgeOptions &options) {
  const Bytes executable = readFile(options.executable);
  if (sha256Hex(executable) != kUsaExeSha256)
    fail("decomp ABI manifest requires USA v1.0 SLUS_005.94");
  Sources sources(options.directory);
  const auto exeWord = [&](uint32_t pc) {
    const uint32_t offset = pc - 0x80010000 + 2048;
    if (offset + 4 > executable.size())
      fail("executable is too short");
    return word(executable, offset);
  };

  // USA FS_LoadStageSync calls LoadStageFiles then CDBIOS_ReadSync. The native
  // adapter interleaves those original consumers with CD transactions.
  {
    const uint32_t entry = 0x80024A64;
    if (exeWord(entry + 3 * 4) != 0x0c009228 || exeWord(entry + 7 * 4) != 0x0c008e88)
      fail("FS_LoadStageSync retail call identity mismatch");
    const std::string marker = fmt::format("    PS1_FUNCTION_TRACE_HOOK(ctx, 0x{:08X}u);", entry);
    const auto owners = sources.owners(marker);
    if (owners.size() != 1)
      fail("expected one USA FS_LoadStageSync binding");
    const std::string hook = fmt::format(
        "\n    if (RECOMP_GAME_HOOK(ctx, RECOMP_HOOK_MGS_TRY_FAST_STAGE_SYNC, 0x{:08X}u)) return;",
        entry);
    if (sources.original(owners[0]).find(marker + hook) == std::string::npos)
      sources.set(owners[0], insertedAfter(sources.original(owners[0]), marker, hook));
  }
  // USA GM_ActControl moves a CONTROL by its step with the map's collision.
  // The host sets the player's step just before it, for walking in first
  // person (games/mgs_first_person.cpp); the retail body always runs.
  {
    const uint32_t entry = 0x80026FA4;
    if (exeWord(entry) != 0x27bdffa8 || exeWord(entry + 4) != 0xafb1003c ||
        exeWord(entry + 8) != 0x00808821 ||
        exeWord(0x8005D0F4) != (0x0c000000 | ((entry >> 2) & 0x3ffffff)))
      fail("GM_ActControl retail identity mismatch");
    const std::string marker = fmt::format("    PS1_FUNCTION_TRACE_HOOK(ctx, 0x{:08X}u);", entry);
    const auto owners = sources.owners(marker);
    if (owners.size() != 1)
      fail("expected one USA GM_ActControl binding");
    const std::string hook = fmt::format(
        "\n    RECOMP_GAME_HOOK(ctx, RECOMP_HOOK_MGS_BEFORE_ACT_CONTROL, 0x{:08X}u);", entry);
    const std::string &current = sources.current(owners[0]);
    if (current.find(marker + hook) == std::string::npos)
      sources.set(owners[0], insertedAfter(current, marker, hook));
  }
  // USA PCX uploads are synchronous HLE LoadImage calls. Retire precisely
  // their scratch allocation after the original deferred free in a burst.
  for (const auto &[pc, target] : std::vector<std::pair<uint32_t, uint32_t>>{
           {0x8002079C, 0x8009259C}, {0x800207A8, 0x8009259C}, {0x800207B8, 0x800165F8}})
    if (exeWord(pc) != (0x0c000000 | ((target >> 2) & 0x3ffffff)))
      fail("PCX upload/free instruction identity mismatch");
  {
    const std::string marker = "    PS1_PC_TRACE_HOOK(ctx, 0x800207C0u);";
    const auto owners = sources.owners(marker);
    if (owners.size() != 1)
      fail("expected one USA PCX scratch lifetime boundary");
    const std::string hook =
        "\n    RECOMP_GAME_HOOK(ctx, RECOMP_HOOK_MGS_RELEASE_FAST_PCX_SCRATCH, 0x800207C0u);";
    const std::string &current = sources.current(owners[0]);
    if (current.find(marker + hook) == std::string::npos)
      sources.set(owners[0], insertedAfter(current, marker, hook));
  }
  for (const uint32_t entry : kEntries) {
    const std::string marker = fmt::format("    PS1_FUNCTION_TRACE_HOOK(ctx, 0x{:08X}u);", entry);
    const auto owners = sources.owners(marker);
    if (owners.size() != 1)
      fail(fmt::format("expected exactly one generated entry for {:08X}", entry));
    const std::string hook = fmt::format(
        "\n    if (RECOMP_GAME_HOOK(ctx, RECOMP_HOOK_MGS_TRY_DECOMPILED, 0x{:08X}u)) return;", entry);
    const std::string &current = sources.current(owners[0]);
    if (current.find(marker + hook) == std::string::npos)
      sources.set(owners[0], insertedAfter(current, marker, hook));
  }
  // Overlay addresses overlap other stages. Bind by the generated overlay
  // symbol and verified retail bytes, never by a global PC match.
  if (!sources.owners("void overlay_usa_change__800C699C(").empty()) {
    const fs::path overlay = options.changeOverlay.empty()
                                 ? options.overlayDirectory / "change.bin"
                                 : options.changeOverlay;
    if (sha256Hex(readFile(overlay)) != kChangeSha256)
      fail("disc-change ABI requires verified USA change.bin");
    for (const uint32_t entry : kDiscEntries) {
      const std::string marker = fmt::format(
          "void overlay_usa_change__{:08X}(uint8_t* rdram, recomp_context* ctx) {{\n"
          "    PS1_FUNCTION_TRACE_HOOK(ctx, 0x{:08X}u);",
          entry, entry);
      const auto owners = sources.owners(marker);
      if (owners.size() != 1)
        fail(fmt::format("expected one USA disc-change binding for {:08X}", entry));
      const std::string hook = fmt::format(
          "\n    if (RECOMP_GAME_HOOK(ctx, RECOMP_HOOK_MGS_TRY_DISC_CHANGE, 0x{:08X}u)) return;",
          entry);
      const std::string &current = sources.current(owners[0]);
      if (current.find(marker + hook) == std::string::npos)
        sources.set(owners[0], insertedAfter(current, marker, hook));
    }
  }
  for (const auto &[name, entry] : kMovieDmaEntries) {
    const std::string function = fmt::format(
        "void overlay_usa_{}__{:08X}(uint8_t* rdram, recomp_context* ctx) {{", name, entry);
    const auto owners = sources.owners(function);
    if (owners.empty())
      continue; // this overlay was not compiled in the selected campaign
    if (owners.size() != 1)
      fail(fmt::format("ambiguous DecDCTin boundary in {}", name));
    validateDctIn(readFile(options.overlayDirectory / (std::string(name) + ".bin")), entry);
    std::string current = sources.current(owners[0]);
    const size_t start = current.find(function);
    const size_t end = current.find("\n}", start);
    if (start == std::string::npos || end == std::string::npos)
      fail(fmt::format("missing DecDCTin body in {}", name));
    std::string body = current.substr(start, end - start);
    const uint32_t pc = entry + 0x6c;
    const std::string marker = fmt::format("    PS1_PC_TRACE_HOOK(ctx, 0x{:08X}u);", pc);
    size_t count = 0;
    for (size_t at = body.find(marker); at != std::string::npos;
         at = body.find(marker, at + marker.size()))
      ++count;
    if (count != 1)
      fail(fmt::format("missing portable DecDCTin return in {}", name));
    const std::string hook =
        fmt::format("\n    RECOMP_BIOS_DRAIN(ctx, 0x{:08X}u); // completed SDK DMA IRQs", pc);
    if (body.find(marker + hook) == std::string::npos)
      sources.set(owners[0], current.substr(0, start) + insertedAfter(body, marker, hook) +
                                 current.substr(end));
  }
  // Validate all entries before changing any output file.
  return sources.write();
}

} // namespace mgsbyo
