#include <mgsbyo/prepare_native.h>

#include <algorithm>
#include <array>
#include <fmt/format.h>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <toml.hpp>
#include <vector>

#include <mgsbyo/disc.h>
#include <mgsbyo/overlay_catalog.h>
#include <mgsbyo/sha256.h>
#include <ps1recomp/analyze.h>

namespace mgsbyo {
namespace fs = std::filesystem;
namespace {

[[noreturn]] void fail(const std::string &message) {
  throw std::runtime_error(message);
}

uint32_t exeWord(const Bytes &data, uint32_t fileOffset) {
  if (fileOffset + 4 > data.size())
    fail("executable is too short");
  return uint32_t(data[fileOffset]) | uint32_t(data[fileOffset + 1]) << 8 |
         uint32_t(data[fileOffset + 2]) << 16 |
         uint32_t(data[fileOffset + 3]) << 24;
}

// File offset of a main-RAM address in the PS-X EXE (text at 0x80010000).
constexpr uint32_t exeOffset(uint32_t address) {
  return (address & 0x1fffff) - 0x10000 + 2048;
}

void requireWords(const Bytes &data, uint32_t address,
                  std::initializer_list<uint32_t> words) {
  uint32_t offset = exeOffset(address);
  for (const uint32_t expected : words) {
    if (exeWord(data, offset) != expected)
      fail(fmt::format("USA executable identity mismatch at {:08X}", address));
    offset += 4;
  }
}

std::string pyList(const std::vector<uint32_t> &values) {
  std::string out = "[";
  for (size_t i = 0; i < values.size(); ++i)
    out += (i ? ", " : "") + std::to_string(values[i]);
  return out + "]";
}

void replaceAll(std::string &s, const std::string &from, const std::string &to) {
  for (size_t at = s.find(from); at != std::string::npos;
       at = s.find(from, at + to.size()))
    s.replace(at, from.size(), to);
}

bool replaceFirst(std::string &s, const std::string &from, const std::string &to) {
  const size_t at = s.find(from);
  if (at == std::string::npos)
    return false;
  s.replace(at, from.size(), to);
  return true;
}

uint32_t parseAddress(const toml::value &row) {
  return uint32_t(std::stoul(toml::find<std::string>(row, "address"), nullptr, 16));
}

std::vector<toml::value> rows(const toml::value &doc, const char *kind) {
  if (!doc.contains(kind))
    return {};
  const auto &array = toml::find(doc, kind).as_array();
  return {array.begin(), array.end()};
}

// The analyzer's sections, split before every "[[" like re.split(r'(?=\[\[)').
std::vector<std::string> splitSections(const std::string &text) {
  std::vector<std::string> out;
  size_t start = 0;
  for (size_t at = text.find("[[", 1); at != std::string::npos;
       at = text.find("[[", at + 1)) {
    out.push_back(text.substr(start, at - start));
    start = at;
  }
  out.push_back(text.substr(start));
  if (text.starts_with("[["))
    out.insert(out.begin(), std::string());
  return out;
}

std::optional<uint32_t> firstAddress(const std::string &section) {
  static const std::string key = "address = \"0x";
  for (size_t at = section.find(key); at != std::string::npos;
       at = section.find(key, at + 1)) {
    size_t end = at + key.size();
    while (end < section.size() && std::isxdigit(uint8_t(section[end])))
      ++end;
    if (end > at + key.size() && end < section.size() && section[end] == '"')
      return uint32_t(std::stoul(section.substr(at + key.size(), end - at - key.size()),
                                 nullptr, 16));
  }
  return std::nullopt;
}

struct Specification {
  const char *name;
  const char *digest;
  uint32_t codeEnd;
  int identitySize;
};

constexpr std::array<Specification, 5> kSpecifications{{
    {"d00a", "8d69b08b378fd6124a1390e82097477fde4b71c9161a7d27cdfdb93b422dfb38", 0x800e3a8c, 64},
    {"s00a", "0162b192109171aa249343e10340f0756efe2f03694f51b5844cbb20797be96f", 0x800e3688, 64},
    {"s01a", "bd046ff36bc34bb60f845d6139be04ac0c000e0f526746209acbeb4fa354e84b", 0x800e74b4, 64},
    {"title", "8a909480158d16c1f6849df915751ce927335d0d6df5a7849a5bc20fdd042c71", 0x800d60fc, 16},
    {"opening", "359a5fffcf6555bb40861beea2d576691770fbe015d524d1395b2101c1884db8", 0x800cff24, 64},
}};

// Verified callback references in USA overlay code/actor tables. These entries
// follow JR RA/NOP but lack prologues or direct JAL callers. Order matters:
// it is the order of the generated sections.
const std::vector<std::pair<std::string, std::vector<uint32_t>>> kCallbacks = {
    // USA GV_SetNamedActor third argument: title destructor at 800D6070 stores
    // 2 to 800AFBA8; opening's destructor is an empty JR RA/NOP.
    {"title", {0x800d5f30}},
    {"opening", {0x800c7f6c}},
    {"d00a", {0x800c850c, 0x800c8bb4, 0x800c9abc, 0x800d29ac, 0x800d4210,
              0x800d634c, 0x800db2c0, 0x800db7c8, 0x800dd940, 0x800e38e4}},
    {"s01a", {0x800c7574, 0x800cb6c0, 0x800cbd68, 0x800ccc70, 0x800d5b60,
              0x800d73c4, 0x800de990, 0x800dec84, 0x800e0804, 0x800e5b08,
              0x800e63bc, 0x800e6f0c, 0x800e7110}},
    {"s00a", {0x800c6120, 0x800c896c, 0x800c9014, 0x800c9f1c, 0x800d2e0c,
              0x800d4670, 0x800d6328, 0x800d661c, 0x800daf60, 0x800db464,
              0x800ddc40, 0x800e22dc, 0x800e2db8, 0x800e3060, 0x800e3264}},
};

// Direct overlay JALs into verified main-function interiors: register native
// entries rather than taking the private interpreter path.
const std::vector<std::pair<uint32_t, std::vector<uint32_t>>> kMainEntries = {
    // Credits/ending2 call DG_GetDisplayEnv directly at the leaf after
    // DG_BackGroundBlack. USA JALs return to 800C9AFC and 800C9BF8.
    {0x80017f64, {0x80018008}},
    {0x8001c65c, {0x8001c680}},
    // s04c post-Ocelot demo, direct JAL at USA 0x800C777C.
    {0x80024b0c, {0x80024c64}},
    {0x8002778c, {0x80027838}},
    {0x800279ec, {0x80027a44, 0x80027a94}},
    // Direct calls in tower geometry/rope, Meryl and escape overlays.
    {0x80027ed4, {0x80027f58}},
    {0x80032380, {0x80032498}},
    {0x8002f610, {0x8002f6c0}},
    {0x8003189c, {0x80031940}},
    {0x80033428, {0x800334d4}},
    {0x80034b64, {0x80034bd8}},
    {0x8003a01c, {0x8003a074}},
    {0x8003a918, {0x8003a928}},
    {0x8003b028, {0x8003b090}},
    {0x8003f088, {0x8003f09c}},
    {0x80041100, {0x80041114}},
    // Retail memory-card load menu (abst: caller return 800C6CEC).
    {0x80044c5c, {0x80044d2c}},
    {0x80052254, {0x80052288, 0x8005229c}},
    {0x80062744, {0x800627b0}},
    {0x800723f8, {0x800724f4}},
    {0x80081aa4, {0x80081be0, 0x80081c20, 0x80081cf8}},
    {0x8008b168, {0x8008b180}},
    {0x8008f7d0, {0x8008f7f0, 0x8008f8f4}},
    {0x80093134, {0x80093174}},
    {0x80095244, {0x80095360}},
    {0x80095ee8, {0x80095f40}},
};

void verifyExecutable(const Bytes &data) {
  if (sha256Hex(data) != kUsaExeSha256)
    fail("Expected the verified USA v1.0 executable; refusing address patches");
  // CD_sync poll: the original delay slot sets a0=-1 before VSync.
  requireWords(data, 0x8008ff54, {0x2404ffff});
  requireWords(data, 0x80017b38, {0x84830006});
  // DG_SortChanlSystem dispatch, including channel/buffer argument setup.
  requireWords(data, 0x80018774,
               {0x3c04800b, 0x24844164, 0x02602821, 0x8e420000, 0x26520004,
                0x0040f809, 0x2631ffff});
  requireWords(data, 0x8001A618, {0x27bdffd0});
  requireWords(data, 0x80019F60, {0x27bdffc8});
  requireWords(data, 0x80019CDC, {0x27bdffe8});
  requireWords(data, 0x80019F48, {0xac860000});
  // Ocelot's loader calls this leaf entry directly (USA s04b: JAL at
  // 0x800D8A00). The analyzer includes it after the preceding routine's JR.
  requireWords(data, 0x8003b090, {0x3c02800a, 0x24420a1c, 0x03e00008, 0});
  // USA DG_GetDisplayEnv leaf used by the credits overlay.
  requireWords(data, 0x80018008, {0x3c02800b, 0x24422d78, 0x03e00008, 0});
}

// Python json.dumps(obj, indent=2) for the campaign report.
class JsonWriter {
public:
  std::string text;
  void open(char c) { text += c; ++depth_; first_ = true; }
  void close(char c) {
    --depth_;
    if (!first_)
      newline();
    text += c;
    first_ = false;
  }
  void key(const std::string &k) { item(); text += jsonQuote(k) + ": "; }
  void item() {
    if (!first_)
      text += ',';
    newline();
    first_ = false;
  }
  void value(const std::string &raw) { text += raw; }
  void numbers(const std::vector<uint32_t> &values) {
    if (values.empty()) {
      text += "[]";
      return;
    }
    open('[');
    for (const uint32_t v : values) {
      item();
      text += std::to_string(v);
    }
    close(']');
  }

private:
  void newline() { text += '\n' + std::string(size_t(depth_) * 2, ' '); }
  int depth_ = 0;
  bool first_ = true;
};

std::string catalogJson(const std::string &archiveDigest,
                        const std::vector<OverlayDescription> &catalogue) {
  JsonWriter w;
  w.open('{');
  w.key("archive_sha256");
  w.value(jsonQuote(archiveDigest));
  w.key("note");
  w.value(jsonQuote("Candidate static coverage only; reached-stage TAS validation is required."));
  w.key("overlays");
  if (catalogue.empty()) {
    w.value("[]");
  } else {
    w.open('[');
    for (const OverlayDescription &e : catalogue) {
      w.item();
      w.open('{');
      w.key("stage");
      w.value(jsonQuote(e.stage));
      w.key("sha256");
      w.value(jsonQuote(e.sha256));
      w.key("resource_size");
      w.value(std::to_string(e.resourceSize));
      w.key("code_size");
      w.value(std::to_string(e.codeSize));
      w.key("code_end");
      w.value(jsonQuote(fmt::format("0x{:08X}", kOverlayBase + e.codeSize)));
      w.key("actor_table_size");
      w.value(std::to_string(e.actorTableSize));
      w.key("additional_functions");
      w.numbers(e.additionalFunctions);
      w.key("derivation");
      w.value(jsonQuote(e.derivation));
      w.key("playability");
      w.value(jsonQuote("unverified"));
      if (e.identitySize >= 0) {
        w.key("identity_size");
        w.value(std::to_string(e.identitySize));
      }
      if (!e.additionalIdentityOffsets.empty()) {
        w.key("additional_identity_offsets");
        w.numbers(e.additionalIdentityOffsets);
      }
      w.close('}');
    }
    w.close(']');
  }
  w.close('}');
  return w.text + "\n";
}

std::string overlaySection(const std::string &name, uint32_t size,
                           int identitySize) {
  return fmt::format("\n[[overlays]]\nname = \"usa_{}\"\nram_base = {}\nsize = {}\n"
                     "binary_path = \"overlays/usa/{}.bin\"\nidentity_size = {}\n",
                     name, kOverlayBase, size, name, identitySize);
}

// Replaces the list after the first `additional_functions = ` line that follows
// the stage's name line (the Python re.subn with a lazy line match).
bool replaceAdditionalFunctions(std::string &s, const std::string &name,
                                const std::vector<uint32_t> &addresses) {
  const std::string anchor = "name = \"usa_" + name + "\"\n";
  const size_t at = s.find(anchor);
  if (at == std::string::npos)
    return false;
  static const std::string key = "additional_functions = ";
  for (size_t line = at + anchor.size(); line < s.size();) {
    const size_t end = s.find('\n', line);
    if (end == std::string::npos)
      return false;
    if (s.compare(line, key.size(), key) == 0 && s[line + key.size()] == '[') {
      const size_t open = line + key.size();
      const size_t close = s.rfind(']', end);
      if (close != std::string::npos && close > open) {
        s.replace(open, close + 1 - open, pyList(addresses));
        return true;
      }
    }
    line = end + 1;
  }
  return false;
}

} // namespace

std::string jsonQuote(const std::string &text) {
  std::string out = "\"";
  for (size_t i = 0; i < text.size(); ++i) {
    const uint8_t c = uint8_t(text[i]);
    switch (c) {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    case '\b': out += "\\b"; break;
    case '\f': out += "\\f"; break;
    default:
      if (c < 0x20) {
        out += fmt::format("\\u{:04x}", c);
      } else if (c < 0x80) {
        out += char(c);
      } else {
        // UTF-8 to \uXXXX (surrogate pairs above the BMP), as ensure_ascii.
        uint32_t cp = 0;
        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        cp = c & (0x3F >> extra);
        for (int k = 0; k < extra && i + 1 < text.size(); ++k)
          cp = (cp << 6) | (uint8_t(text[++i]) & 0x3F);
        if (cp >= 0x10000) {
          cp -= 0x10000;
          out += fmt::format("\\u{:04x}\\u{:04x}", 0xD800 + (cp >> 10),
                             0xDC00 + (cp & 0x3FF));
        } else {
          out += fmt::format("\\u{:04x}", cp);
        }
      }
    }
  }
  return out + "\"";
}

fs::path cueImage(const fs::path &cue) {
  std::ifstream in(cue);
  std::string line;
  while (std::getline(in, line)) {
    const size_t at = line.find("FILE");
    if (at == std::string::npos ||
        line.find_first_not_of(" \t") != at)
      continue;
    const size_t open = line.find('"', at);
    const size_t close = open == std::string::npos ? open : line.find('"', open + 1);
    if (close != std::string::npos) {
      const fs::path image = cue.parent_path() / line.substr(open + 1, close - open - 1);
      if (fs::exists(image))
        return image;
    }
    break;
  }
  std::vector<fs::path> images;
  for (const auto &entry : fs::directory_iterator(cue.parent_path()))
    if (entry.path().extension() == ".bin")
      images.push_back(entry.path());
  if (images.size() != 1)
    fail("cannot tell which .bin belongs to " + cue.string());
  return images.front();
}

fs::path prepareNative(const PrepareOptions &options) {
  const fs::path exe = fs::canonical(options.exe);
  const fs::path cue = fs::canonical(options.cue);
  const Bytes data = readFile(exe);
  verifyExecutable(data);

  fs::create_directories(options.dataDir);
  const fs::path analysis = options.dataDir / "mgs.usa.analysis.toml";
  std::string analyzerError;
  if (!ps1recomp::analyzeExecutable(exe.string(), analysis.string().c_str(), {},
                                    &analyzerError))
    fail("analyzer failed: " + analyzerError);

  std::string analysisText;
  {
    std::ifstream in(analysis, std::ios::binary);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    analysisText = buffer.str();
  }
  const toml::value parsed = toml::parse(analysis.string());
  std::set<uint32_t> nativeSdk, existing, boundarySet;
  for (const auto &row : rows(parsed, "hle_functions")) {
    const std::string library = toml::find<std::string>(row, "library");
    const std::string name = toml::find<std::string>(row, "name");
    if (library == "libcd" || library == "libgte" || name == "libgpu_DrawOTagEnv" ||
        name == "libgpu_ResetGraph")
      nativeSdk.insert(parseAddress(row));
  }
  for (const auto &row : rows(parsed, "functions"))
    existing.insert(parseAddress(row));
  for (const char *kind : {"functions", "stubs", "hle_functions"})
    for (const auto &row : rows(parsed, kind))
      boundarySet.insert(parseAddress(row));

  std::string s;
  for (std::string section : splitSections(analysisText)) {
    if (section.starts_with("[[functions]]") &&
        section.find("address = \"0x8009FA28\"") != std::string::npos)
      continue; // data begins immediately after the final jr ra delay slot
    const auto address = firstAddress(section);
    const bool native = address && nativeSdk.contains(*address);
    if (section.starts_with("[[stubs]]") && native)
      continue;
    if (section.starts_with("[[hle_functions]]") && native) {
      replaceAll(section, "hle = true", "hle = false");
      replaceAll(section, "stub_type = \"stub\"", "stub_type = \"recompile\"");
    }
    s += section;
  }
  for (const auto &[owner, entries] : kMainEntries) {
    std::string aliases;
    for (size_t i = 0; i < entries.size(); ++i)
      aliases += fmt::format("{}\"0x{:08X}\"", i ? ", " : "", entries[i]);
    const std::string key = fmt::format("address = \"0x{:08X}\"", owner);
    replaceFirst(s, key, key + "\nentry_aliases = [" + aliases + "]");
  }
  for (const auto &[name, address] : std::vector<std::pair<const char *, uint32_t>>{
           {"ResetCallback", 0x8009ae54}, {"InterruptCallback", 0x8009ae84},
           {"DMACallback", 0x8009aeb4}, {"CheckCallback", 0x8009afa8},
           {"VSync", 0x8009ac44}})
    s += fmt::format("\n[[hle_functions]]\nsubsystem = \"Other\"\nhle = true\nstub_type = "
                     "\"stub\"\nlibrary = \"libetc\"\nname = \"libetc_{}\"\naddress = "
                     "\"0x{:08X}\"\n",
                     name, address);
  // RecompOne MIT PsyQ signatures, verified against this fingerprinted EXE.
  for (const auto &[name, address] : std::vector<std::pair<const char *, uint32_t>>{
           {"PadInitDirect", 0x8009ee48}, {"PadStartCom", 0x8009d524},
           {"PadStopCom", 0x8009d5f0}, {"PadGetState", 0x8009cdf4},
           {"PadInfoMode", 0x8009ceb4}, {"PadInfoAct", 0x8009cfac},
           {"PadSetAct", 0x8009d1a8}, {"PadSetActAlign", 0x8009d128},
           {"PadSetMainMode", 0x8009d160}})
    s += fmt::format("\n[[hle_functions]]\nsubsystem = \"Other\"\nhle = true\nstub_type = "
                     "\"stub\"\nlibrary = \"libpad\"\nname = \"libpad_{}\"\naddress = "
                     "\"0x{:08X}\"\n",
                     name, address);
  // The analyzer omitted the bodies of these initially HLE-matched wrappers.
  for (const uint32_t start : nativeSdk) {
    if (existing.contains(start))
      continue;
    const auto end = boundarySet.upper_bound(start);
    if (end == boundarySet.end())
      fail(fmt::format("no boundary after {:08X}", start));
    s += fmt::format("\n[[functions]]\nname = \"func_{:08X}\"\naddress = \"0x{:08X}\"\nsize = "
                     "{}\nleaf = false\nsource = \"verified_sdk_boundary\"\n",
                     start, start, *end - start);
  }
  s += fmt::format("\n[recompiler]\ntranslation_units = {}\n", options.campaign ? 160 : 32);
  s += "\n[disc]\nexe_path = " + jsonQuote(exe.string()) +
       "\ncue_path = " + jsonQuote(cue.string()) + "\n";
  if (options.disc2Cue)
    s += "additional_cues = [" + jsonQuote(fs::canonical(*options.disc2Cue).string()) + "]\n";
  s += "\n[video]\nbackend = \"vulkan\"\nvsync = false\npgxp = false\ntrue_depth = "
       "false\ntrue_color = false\n";
  s += "\n[game]\nprofile = \"mgs_usa_v1_0\"\nwidescreen_16_9 = true\nfast_loading = "
       "true\n\n[timing]\nvideo_standard = \"ntsc\"\n";
  s += "\n[instruction_overrides]\n\"0x8008FF54\" = \"RECOMP_BIOS_DRAIN(ctx, 0x8008FF50u); "
       "pgxp_addiu(ctx, 4, 0, -1);\"\n";
  s += "\n\"0x80017B38\" = \"RECOMP_GAME_HOOK(ctx, RECOMP_HOOK_MGS_ADJUST_PROJECTION, "
       "0x80017B38u); pgxp_invalidate_gpr(ctx, 3); ctx->r3 = (int16_t)MEM_READ16(ctx, "
       "ctx->r4 + 6);\"\n";
  // Observe DG_ChanlUnits[1] before bounds and [6] before sorting. Hooks at
  // the default callback entries were bypassed by s12c's fog replacements.
  s += "\n\"0x80018780\" = \"RECOMP_GAME_HOOK(ctx, RECOMP_HOOK_MGS_BEFORE_CHANNEL_UNIT, "
       "0x80018780u); pgxp_invalidate_gpr(ctx, 2); ctx->r2 = pgxp_load_word(ctx, 2, "
       "ctx->r18);\"\n";
  // Observe subdivision lineage without modifying original subdivision or RAM.
  for (const auto &[pc, hook, original] :
       std::vector<std::tuple<uint32_t, const char *, const char *>>{
           {0x8001A618, "RECOMP_HOOK_MGS_BEGIN_MESH_DIVIDE", "pgxp_addiu(ctx, 29, 29, -48);"},
           {0x80019F60, "RECOMP_HOOK_MGS_MESH_DIVIDE_GRID", "pgxp_addiu(ctx, 29, 29, -56);"},
           {0x80019CDC, "RECOMP_HOOK_MGS_MESH_DIVIDE_COPY", "pgxp_addiu(ctx, 29, 29, -24);"},
           {0x80019F48, "RECOMP_HOOK_MGS_MESH_DIVIDE_PACKET",
            "pgxp_store_word(ctx, 6, ctx->r4, ctx->r6);"}}) {
    const std::string code =
        fmt::format("RECOMP_GAME_HOOK(ctx, {}, 0x{:08X}u); {}", hook, pc, original);
    s += fmt::format("\n\"0x{:08X}\" = {}\n", pc, jsonQuote(code));
  }

  const Disc disc(options.image.empty() ? cueImage(cue) : options.image);
  const auto files = disc.files();
  const auto record = files.find("/MGS/STAGE.DIR");
  if (record == files.end())
    fail("the disc has no /MGS/STAGE.DIR");
  const Bytes archive = disc.read(record->second.lba, record->second.size);
  const fs::path overlayDir = options.dataDir / "overlays" / "usa";
  fs::create_directories(overlayDir);
  for (const Specification &spec : kSpecifications) {
    const auto payload = stageOverlay(archive, spec.name);
    if (options.verifyOverlayDigests && sha256Hex(payload) != spec.digest)
      fail(fmt::format("Unexpected USA {} overlay", spec.name));
    writeFile(overlayDir / (std::string(spec.name) + ".bin"), payload);
    s += overlaySection(spec.name, spec.codeEnd - kOverlayBase, spec.identitySize);
  }
  static constexpr uint8_t kReturn[8] = {0x08, 0x00, 0xe0, 0x03, 0, 0, 0, 0};
  for (const auto &[stage, addresses] : kCallbacks) {
    const Bytes payload = readFile(overlayDir / (stage + ".bin"));
    for (const uint32_t address : addresses) {
      const uint32_t offset = address - kOverlayBase;
      if (offset < 8 || offset > payload.size() ||
          !std::equal(kReturn, kReturn + 8, payload.begin() + (offset - 8)))
        fail(fmt::format("Unexpected callback boundary {}: {:08x}", stage, address));
    }
    replaceAll(s, "name = \"usa_" + stage + "\"\n",
               "name = \"usa_" + stage + "\"\nadditional_functions = " + pyList(addresses) +
                   "\n");
  }

  if (options.campaign) {
    std::map<std::string, const Specification *> known;
    for (const Specification &spec : kSpecifications)
      known[spec.name] = &spec;
    std::map<std::string, std::vector<uint32_t>> callbacks(kCallbacks.begin(),
                                                           kCallbacks.end());
    std::vector<OverlayDescription> catalogue;
    std::map<std::string, std::span<const uint8_t>> images;
    for (const Stage &stage : stages(archive)) {
      const std::string &name = stage.name;
      if (name.starts_with("vr") || name.starts_with("select") || name == "camera" ||
          name == "sound" || name == "demosel")
        continue;
      for (const StageMember &member : stageMembers(stage.data)) {
        if (member.extension != 'b')
          continue;
        OverlayDescription entry = describeOverlay(name, member.payload);
        images[name] = member.payload;
        if (const auto k = known.find(name); k != known.end()) {
          if (entry.codeSize != k->second->codeEnd - kOverlayBase)
            fail("Candidate extent disagrees with verified " + name);
          // Verified boot/menu stages still need newly discovered callback
          // boundaries: historical entries plus the campaign scan.
          std::vector<uint32_t> addresses = callbacks[name];
          addresses.insert(addresses.end(), entry.additionalFunctions.begin(),
                           entry.additionalFunctions.end());
          std::sort(addresses.begin(), addresses.end());
          addresses.erase(std::unique(addresses.begin(), addresses.end()),
                          addresses.end());
          if (!replaceAdditionalFunctions(s, name, addresses))
            fail("Missing callback section for verified " + name);
          entry.additionalFunctions = addresses;
          entry.derivation = "previously donor-verified extent; historical entries plus "
                             "current callback scan";
          catalogue.push_back(std::move(entry));
          continue;
        }
        writeFile(overlayDir / (name + ".bin"), member.payload);
        // Match immutable constructor addresses without including the mutable
        // globals after short actor tables (e.g. change.b).
        const int identitySize = int(std::min<uint32_t>(64, entry.actorTableSize));
        s += overlaySection(name, entry.codeSize, identitySize) +
             "additional_functions = " + pyList(entry.additionalFunctions) + "\n";
        entry.identitySize = identitySize;
        catalogue.push_back(std::move(entry));
      }
    }
    const auto identity = [&](const OverlayDescription &e) {
      if (e.identitySize >= 0)
        return size_t(e.identitySize);
      const auto k = known.find(e.stage);
      return size_t(k == known.end() ? 64 : k->second->identitySize);
    };
    const auto prefix = [](std::span<const uint8_t> d, size_t n) {
      return d.first(std::min(n, d.size()));
    };
    const auto same = [](std::span<const uint8_t> a, std::span<const uint8_t> b) {
      return std::equal(a.begin(), a.end(), b.begin(), b.end());
    };
    for (size_t i = 0; i < catalogue.size(); ++i) {
      for (size_t j = i + 1; j < catalogue.size(); ++j) {
        OverlayDescription &entry = catalogue[i];
        OverlayDescription &other = catalogue[j];
        const auto left = images[entry.stage], right = images[other.stage];
        const size_t n = std::min(identity(entry), identity(other));
        if (!same(prefix(left, n), prefix(right, n)) ||
            same(prefix(left, entry.codeSize), prefix(right, other.codeSize)))
          continue;
        const int64_t start = int64_t(std::max(entry.actorTableSize, other.actorTableSize)) + 8;
        const int64_t stop = int64_t(std::min(entry.codeSize, other.codeSize)) - 3;
        std::optional<uint32_t> offset;
        for (int64_t k = start; k < stop; k += 4)
          if (!same(left.subspan(size_t(k), 4), right.subspan(size_t(k), 4))) {
            offset = uint32_t(k);
            break;
          }
        if (!offset)
          fail("No immutable code identity separates " + entry.stage + " and " +
               other.stage);
        entry.additionalIdentityOffsets.push_back(*offset);
        other.additionalIdentityOffsets.push_back(*offset);
      }
    }
    for (OverlayDescription &entry : catalogue) {
      auto &offsets = entry.additionalIdentityOffsets;
      if (offsets.empty())
        continue;
      std::sort(offsets.begin(), offsets.end());
      offsets.erase(std::unique(offsets.begin(), offsets.end()), offsets.end());
      replaceAll(s, "name = \"usa_" + entry.stage + "\"\n",
                 "name = \"usa_" + entry.stage + "\"\nadditional_identity_offsets = " +
                     pyList(offsets) + "\n");
    }
    writeFile(overlayDir / "campaign-catalog.json",
              catalogJson(sha256Hex(archive), catalogue));
  }
  const fs::path output = options.dataDir / "mgs.usa.native.toml";
  writeFile(output, s);
  return output;
}

} // namespace mgsbyo
