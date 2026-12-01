// translation_cache.cpp -- libtcc compile, seal and in-memory load.
#include <mgsbyo/translation_cache.h>

#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>

#include <libtcc.h>

#include <mgsbyo/disc.h>
#include <mgsbyo/sha256.h>
#include <mgsbyo/translator_id.h>

#if defined(__arm__) && !defined(__aarch64__)
// TinyCC's 32-bit ARM code generator calls the EABI division helpers; the
// host binary already links them (compiler-rt), so the objects use those.
extern "C" void __aeabi_idiv();
extern "C" void __aeabi_idivmod();
extern "C" void __aeabi_uidiv();
extern "C" void __aeabi_uidivmod();
#endif

namespace mgsbyo {
namespace fs = std::filesystem;

namespace {

// recomp_abi.h, the only header a translation includes (no include tree
// exists on the device). Generated from the runtime header at build time.
constexpr const char kRecompAbiHeader[] =
#include "mgsbyo_recomp_abi_header.inc"
    ;

constexpr const char *kSealName = "seal.txt";
constexpr const char *kSealMagic = "mgs-byo-seal 1";
constexpr std::size_t kMaxMessages = 8;

#if defined(__aarch64__)
constexpr const char *kTarget = "arm64";
#elif defined(__arm__)
constexpr const char *kTarget = "arm";
#elif defined(__x86_64__)
constexpr const char *kTarget = "x86_64";
#else
#error "no TinyCC code generator for this target"
#endif

// TinyCC keeps per-process state behind its own lock; one compiler at a
// time also bounds memory on the watch.
std::mutex g_tccMutex;

struct Messages {
  std::vector<std::string> lines;
  static void sink(void *opaque, const char *message) {
    auto *self = static_cast<Messages *>(opaque);
    if (self->lines.size() < kMaxMessages)
      self->lines.emplace_back(message);
  }
  std::string text(const std::string &what) const {
    std::string s = what;
    for (const std::string &line : lines)
      s += "\n  " + line;
    return s;
  }
};

struct State {
  TCCState *s = tcc_new();
  Messages messages;
  State() {
    if (s == nullptr)
      throw std::runtime_error("libtcc: out of memory");
    tcc_set_error_func(s, &messages, &Messages::sink);
  }
  ~State() {
    if (s != nullptr)
      tcc_delete(s);
  }
  TCCState *release() {
    TCCState *out = s;
    s = nullptr;
    return out;
  }
};

std::string fileDigest(const fs::path &path, std::uintmax_t *size) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    throw std::runtime_error("cannot read " + path.string());
  Sha256 hash;
  std::vector<char> buffer(1 << 16);
  std::uintmax_t total = 0;
  while (in) {
    in.read(buffer.data(), std::streamsize(buffer.size()));
    const std::streamsize got = in.gcount();
    if (got > 0) {
      hash.update(buffer.data(), std::size_t(got));
      total += std::uintmax_t(got);
    }
  }
  if (size)
    *size = total;
  const auto digest = hash.finish();
  return toHex(digest);
}

std::string textDigest(const std::string &text) {
  return sha256Hex(std::span<const uint8_t>(
      reinterpret_cast<const uint8_t *>(text.data()), text.size()));
}

struct Seal {
  std::string identity;
  std::string compiler;
  struct Object {
    std::string name;
    std::string sha256;
    std::uintmax_t size = 0;
  };
  std::vector<Object> objects;
};

std::string sealBody(const Seal &seal) {
  std::string body = std::string(kSealMagic) + "\n";
  body += "identity " + seal.identity + "\n";
  body += "compiler " + seal.compiler + "\n";
  for (const Seal::Object &object : seal.objects)
    body += "object " + object.name + " " + object.sha256 + " " +
            std::to_string(object.size) + "\n";
  return body;
}

bool fail(std::string *reason, const std::string &why) {
  if (reason)
    *reason = why;
  return false;
}

// Parses and checks seal.txt, then every object it lists.
bool readSeal(const fs::path &cacheDir, const std::string &identity,
              Seal &seal, std::string *reason) {
  std::ifstream in(cacheDir / kSealName, std::ios::binary);
  if (!in)
    return fail(reason, "no seal");
  std::string body, line, closing;
  bool first = true;
  while (std::getline(in, line)) {
    if (line.rfind("seal ", 0) == 0) {
      closing = line.substr(5);
      break;
    }
    if (first && line != kSealMagic)
      return fail(reason, "unknown seal format");
    first = false;
    body += line + "\n";
    std::istringstream fields(line);
    std::string key;
    fields >> key;
    if (key == "identity")
      seal.identity = line.substr(9);
    else if (key == "compiler")
      seal.compiler = line.substr(9);
    else if (key == "object") {
      Seal::Object object;
      if (!(fields >> object.name >> object.sha256 >> object.size) ||
          object.name.find('/') != std::string::npos ||
          object.name.find('\\') != std::string::npos ||
          object.name.empty() || object.name[0] == '.')
        return fail(reason, "malformed seal entry");
      seal.objects.push_back(object);
    }
  }
  if (closing.empty() || closing != textDigest(body))
    return fail(reason, "seal is incomplete or altered");
  if (seal.identity != identity)
    return fail(reason, "made from another disc or translator");
  if (seal.compiler != compilerIdentity())
    return fail(reason, "made by another compiler or ABI");
  if (seal.objects.empty())
    return fail(reason, "no objects");
  for (const Seal::Object &object : seal.objects) {
    std::uintmax_t size = 0;
    std::string digest;
    try {
      digest = fileDigest(cacheDir / object.name, &size);
    } catch (const std::exception &) {
      return fail(reason, "missing " + object.name);
    }
    if (size != object.size || digest != object.sha256)
      return fail(reason, object.name + " does not match its seal");
  }
  return true;
}

} // namespace

std::string compilerIdentity() {
  return std::string("tcc ") + MGS_BYO_TINYCC_VERSION + " " + kTarget +
         " abi " + std::to_string(RECOMP_ABI_VERSION);
}

void compileTranslation(const CompileOptions &options) {
  if (options.sources.empty())
    throw std::runtime_error("nothing to compile");
  std::error_code ignored;
  const fs::path staging = options.cacheDir.string() + ".staging";
  fs::remove_all(options.cacheDir, ignored);
  fs::remove_all(staging, ignored);
  fs::create_directories(staging / "include" / "runtime");
  writeFile(staging / "include" / "runtime" / "recomp_abi.h",
            std::string(kRecompAbiHeader));

  Seal seal;
  seal.identity = options.identity;
  seal.compiler = compilerIdentity();
  std::map<std::string, bool> names;
  try {
    std::size_t done = 0;
    for (const fs::path &source : options.sources) {
      if (options.progress)
        options.progress(done, options.sources.size());
      const std::string name = source.stem().string() + ".o";
      if (!names.emplace(name, true).second)
        throw std::runtime_error("two units named " + name);
      const fs::path object = staging / name;
      {
        std::lock_guard lock(g_tccMutex);
        State state;
        tcc_set_output_type(state.s, TCC_OUTPUT_OBJ);
        tcc_set_options(state.s, "-std=c11 -nostdinc -nostdlib");
        tcc_add_include_path(state.s, (staging / "include").string().c_str());
        tcc_add_include_path(state.s, source.parent_path().string().c_str());
        if (tcc_add_file(state.s, source.string().c_str()) < 0)
          throw std::runtime_error(
              state.messages.text("compiling " + source.filename().string()));
        if (tcc_output_file(state.s, object.string().c_str()) < 0)
          throw std::runtime_error(
              state.messages.text("writing " + name));
      }
      Seal::Object entry;
      entry.name = name;
      entry.sha256 = fileDigest(object, &entry.size);
      seal.objects.push_back(entry);
      ++done;
    }
    if (options.progress)
      options.progress(done, options.sources.size());

    fs::remove_all(staging / "include");
    const std::string body = sealBody(seal);
    writeFile(staging / kSealName, body + "seal " + textDigest(body) + "\n");
    fs::rename(staging, options.cacheDir);
  } catch (...) {
    fs::remove_all(staging, ignored);
    throw;
  }
}

bool sealedCacheValid(const fs::path &cacheDir, const std::string &identity,
                      std::string *reason) {
  Seal seal;
  return readSeal(cacheDir, identity, seal, reason);
}

LoadedTranslation::~LoadedTranslation() {
  if (state_ != nullptr) {
    std::lock_guard lock(g_tccMutex);
    tcc_delete(static_cast<TCCState *>(state_));
  }
}

std::unique_ptr<LoadedTranslation>
loadTranslation(const fs::path &cacheDir, const std::string &identity,
                const recomp_rt_api &rt) {
  Seal seal;
  std::string reason;
  if (!readSeal(cacheDir, identity, seal, &reason))
    throw std::runtime_error("translation cache rejected: " + reason);

  std::lock_guard lock(g_tccMutex);
  State state;
  tcc_set_output_type(state.s, TCC_OUTPUT_MEMORY);
  tcc_set_options(state.s, "-nostdlib");
#if defined(__arm__) && !defined(__aarch64__)
  tcc_add_symbol(state.s, "__aeabi_idiv", reinterpret_cast<const void *>(&__aeabi_idiv));
  tcc_add_symbol(state.s, "__aeabi_idivmod", reinterpret_cast<const void *>(&__aeabi_idivmod));
  tcc_add_symbol(state.s, "__aeabi_uidiv", reinterpret_cast<const void *>(&__aeabi_uidiv));
  tcc_add_symbol(state.s, "__aeabi_uidivmod", reinterpret_cast<const void *>(&__aeabi_uidivmod));
#endif
  for (const Seal::Object &object : seal.objects)
    if (tcc_add_file(state.s, (cacheDir / object.name).string().c_str()) < 0)
      throw std::runtime_error(state.messages.text("loading " + object.name));
  if (tcc_relocate(state.s) < 0)
    throw std::runtime_error(state.messages.text("relocating the translation"));
  auto init = reinterpret_cast<recomp_abi_module_init_fn>(
      tcc_get_symbol(state.s, RECOMP_ABI_MODULE_INIT));
  if (init == nullptr)
    throw std::runtime_error("the translation exports no " RECOMP_ABI_MODULE_INIT);
  const recomp_abi_module *module = init(&rt);
  if (module == nullptr)
    throw std::runtime_error("the translation refused this runtime's ABI");

  std::unique_ptr<LoadedTranslation> loaded(new LoadedTranslation());
  loaded->module_ = module;
  loaded->state_ = state.release();
  return loaded;
}

} // namespace mgsbyo
